// Wi-Fi updates for the gift Orbs. See orb_update.h for what this is and the safety rules.
// Part of this fork (ota-v1, 2026-12-12), not Zion's.
#include "orb_update.h"
#include "config.h"
#include "sdcard.h"
#include "net_fetch.h"
#include "alarm.h"
#include "orb_timer.h"
#include "theme_select.h"
#include "theme_sd.h"
#include "crash_report.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <Update.h>
#include <Preferences.h>
#include <SD.h>
#include <ArduinoJson.h>
#include <time.h>
#include <memory>
#include "esp_ota_ops.h"
#include <esp_heap_caps.h>
#include "esp_heap_caps.h"
#include "mbedtls/pk.h"
#include "mbedtls/sha256.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

// The Arduino core marks a new firmware good the moment it starts unless this says "later".
// Later: we confirm it ourselves once it has proved itself (confirm_if_due below).
extern "C" bool verifyRollbackLater() { return true; }

namespace orb_update {
namespace {

// ---- what this build is -------------------------------------------------------------
// FW_UPDATE_SEQ (config.h) is the one number that orders builds: an Orb installs a manifest
// only when its seq is higher than its own. FW_VERSION stays the human-readable name.
#ifndef FW_UPDATE_SEQ
#error "FW_UPDATE_SEQ must be defined in config.h"
#endif

// Where the signed manifest lives. Changeable from theorb.local/ota for testing against a
// server on the Mac; an empty setting means this default.
static const char *DEFAULT_BASE = "https://kgwild1-stack.github.io/orb-os/updates/";

// The public half of "Orb Update Key/orb-update-private.pem" on Kevin's Mac (ECDSA P-256).
static const char PUBLIC_KEY_PEM[] =
    "-----BEGIN PUBLIC KEY-----\n"
    "MFkwEwYHKoZIzj0CAQYIKoZIzj0DAQcDQgAEaqsdb8xy9aLd6dFy7Oyuk6zT2Ju3\n"
    "xHSZb7l71IDHi9+ovVotxKd3EGHo7iCoYf2S0uR0CLQKFEyB0wKh48tlHg==\n"
    "-----END PUBLIC KEY-----\n";

constexpr size_t MAX_MANIFEST = 48 * 1024;   // gift4: the looks list (~200 bytes a look)
constexpr size_t MAX_SIG      = 160;          // a DER P-256 signature is at most 72 bytes
constexpr int    MAX_TRIES    = 3;            // installs of one seq before giving up on it
constexpr uint32_t BOOT_CHECK_MS    = 5UL * 60 * 1000;   // first check, 5 min after power-up
constexpr uint32_t RECHECK_MS       = 60UL * 60 * 1000;  // then hourly while in the night window
constexpr uint32_t DAY_RETRY_MS     = 6UL * 60 * 60 * 1000;  // by day, an unreachable site waits this long
constexpr uint32_t CONFIRM_MIN_MS   = 3UL * 60 * 1000;   // a new build must run this long...
constexpr uint32_t CONFIRM_ALONE_MS = 15UL * 60 * 1000;  // ...and reach the update site, or run this long
constexpr int NIGHT_FROM = 2, NIGHT_TO = 5;              // install between 02:00 and 04:59 local

// ---- persisted state (NVS namespace "orbupd"; never touches the app's own settings) ----
struct Saved {
    String   base;        // update site override ("" = DEFAULT_BASE)
    uint8_t  pending;     // 1: restart into update mode
    uint32_t trySeq;      // the seq last installed by update mode
    uint8_t  tryCount;    // how many times trySeq has been installed
    uint32_t lastDay;     // yyyymmdd of the last night-window check
    String   lastResult;  // what the last update mode did, for the status page
};
Saved g;

void load() {
    Preferences p;
    p.begin("orbupd", true);
    g.base       = p.getString("base", "");
    g.pending    = p.getUChar("pending", 0);
    g.trySeq     = p.getUInt("tryseq", 0);
    g.tryCount   = p.getUChar("trycount", 0);
    g.lastDay    = p.getUInt("lastday", 0);
    g.lastResult = p.getString("result", "");
    p.end();
}
void save() {
    Preferences p;
    p.begin("orbupd", false);
    p.putString("base", g.base);
    p.putUChar("pending", g.pending);
    p.putUInt("tryseq", g.trySeq);
    p.putUChar("trycount", g.tryCount);
    p.putUInt("lastday", g.lastDay);
    p.putString("result", g.lastResult);
    p.end();
}
String base() {
    String b = g.base.length() ? g.base : String(DEFAULT_BASE);
    if (!b.endsWith("/")) b += "/";
    return b;
}

// ---- runtime state --------------------------------------------------------------------
char     s_status[160] = "not checked yet";
// 2026-12-17: checks run on their own task (see start_check), so the status line is written
// there and read by the web pages on the loop task. It is formatted aside and copied in under
// this lock, so a page never reads half of one line and half of the next.
portMUX_TYPE s_statusMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t s_nextCheckMs = BOOT_CHECK_MS;
volatile bool s_checking = false;          // a check is running on its own task right now
volatile bool s_restartPending = false;    // a check decided to restart into update mode...
volatile uint32_t s_restartAtMs = 0;       // ...which the loop task does, at this time
bool     s_checkNow = false, s_installNow = false;
bool     s_reachedSite = false;      // a signed manifest was fetched and verified this boot
uint32_t s_seenSeq = 0;              // seq of the last verified manifest
String   s_seenVersion;
bool     s_seenWantsFw = false, s_seenWantsFiles = false, s_seenWantsLooks = false;
bool     s_proving = false;          // running a new build not yet confirmed (read once at boot)

void setStatus(const char *fmt, ...) {
    char line[sizeof(s_status)];
    va_list ap; va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    portENTER_CRITICAL(&s_statusMux);
    memcpy(s_status, line, sizeof(s_status));
    portEXIT_CRITICAL(&s_statusMux);
    Serial.printf("[update] %s\n", line);
}
// A copy of the status line, safe to read while a check is writing it.
void status_copy(char *out, size_t n) {
    portENTER_CRITICAL(&s_statusMux);
    strlcpy(out, s_status, n);
    portEXIT_CRITICAL(&s_statusMux);
}

// Update mode's own log, on the card, readable at theorb.local/ota/log. Update mode runs
// before the screen and with nobody watching, so this is the only record of what it did.
static const char *UPDATE_LOG = "/orb-update-log.txt";
void ulog(const char *fmt, ...) {
    char line[200];
    va_list ap; va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    Serial.printf("[update] %s\n", line);
    if (!sdcard::mounted()) return;
    File f = SD.open(UPDATE_LOG, FILE_APPEND);
    if (!f) return;
    f.printf("%7lu ms  %s\n", (unsigned long)millis(), line);
    f.close();
}

// ---- crypto ---------------------------------------------------------------------------
bool sha256_hex_eq(const uint8_t hash[32], const char *hex) {
    if (!hex || strlen(hex) != 64) return false;
    static const char *H = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        const char a = tolower((unsigned char)hex[2 * i]), b = tolower((unsigned char)hex[2 * i + 1]);
        if (a != H[hash[i] >> 4] || b != H[hash[i] & 15]) return false;
    }
    return true;
}

bool signature_ok(const uint8_t *msg, size_t len, const uint8_t *sig, size_t sigLen) {
    uint8_t hash[32];
    if (mbedtls_sha256(msg, len, hash, 0) != 0) return false;
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    bool ok = mbedtls_pk_parse_public_key(&pk, (const unsigned char *)PUBLIC_KEY_PEM, sizeof(PUBLIC_KEY_PEM)) == 0 &&
              mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof(hash), sig, sigLen) == 0;
    mbedtls_pk_free(&pk);
    return ok;
}

// ---- the manifest ---------------------------------------------------------------------
// {
//   "format": 1, "seq": 2, "version": "2.18.01-ota2", "notes": "...",
//   "only": ["AA:BB:CC:DD:EE:FF"],                         (optional: these Orbs only)
//   "firmware": {"url": "fw-2.bin", "size": 4342208, "sha256": "..."},
//   "files": [{"path": "/orb-sounds/westminster.pcm", "url": "...", "size": 448000, "sha256": "..."}]
// }
// A url without "://" is relative to the manifest. Signed byte for byte as served, in
// manifest.sig (raw DER) beside it.
// The parsed manifest lives in PSRAM. With a looks list (32 entries, ~11 KB of JSON) the
// default allocator took ~13 KB of INTERNAL heap, the one the Wi-Fi/TLS buffers, file locks
// and screens share and that is already short (2026-12-12 trace: 49.5 KB -> 36.6 KB free).
struct PsramJsonAllocator : ArduinoJson::Allocator {
    void *allocate(size_t n) override { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
    void deallocate(void *p) override { heap_caps_free(p); }
    void *reallocate(void *p, size_t n) override { return heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }
};
PsramJsonAllocator s_psramJson;
struct Manifest {
    JsonDocument doc{&s_psramJson};
    uint8_t *raw = nullptr;
    ~Manifest() { if (raw) heap_caps_free(raw); }
};

String abs_url(const char *u) {
    if (!u) return String();
    String s(u);
    return s.indexOf("://") > 0 ? s : base() + s;
}

// Fetch and verify. False with s_status saying why.
bool fetch_manifest(Manifest &m) {
    const String b = base();
    size_t len = 0, sigLen = 0;
    uint8_t *sig = nullptr;
    // A fresh query on both, so GitHub's cache (up to 10 minutes) can never hand this Orb a
    // new manifest with an old signature, or keep a just-published one from it (gift4).
    const String q = String("?t=") + String((uint32_t)esp_random(), HEX);
    if (!net_fetch_psram((b + "manifest.json" + q).c_str(), ORB_USER_AGENT, &m.raw, &len, MAX_MANIFEST, 5000, 10000) || !m.raw) {
        setStatus("could not reach the update site");
        return false;
    }
    if (!net_fetch_psram((b + "manifest.sig" + q).c_str(), ORB_USER_AGENT, &sig, &sigLen, MAX_SIG, 5000, 8000) || !sig) {
        setStatus("update site has no signature");
        return false;
    }
    const bool ok = signature_ok(m.raw, len, sig, sigLen);
    heap_caps_free(sig);
    if (!ok) { setStatus("REJECTED: manifest signature does not match this Orb's key"); return false; }
    const DeserializationError je = deserializeJson(m.doc, (const char *)m.raw, len);
    if (je || (m.doc["format"] | 0) != 1) {
        setStatus("manifest unreadable");
        return false;
    }
    s_reachedSite = true;
    return true;
}

bool for_this_orb(const Manifest &m) {
    JsonArrayConst only = m.doc["only"].as<JsonArrayConst>();
    if (only.isNull() || only.size() == 0) return true;
    const String mac = WiFi.macAddress();
    for (JsonVariantConst v : only) if (mac.equalsIgnoreCase(v.as<const char *>())) return true;
    return false;
}

bool wants_firmware(const Manifest &m) {
    const uint32_t seq = m.doc["seq"] | 0;
    if (seq <= FW_UPDATE_SEQ || !for_this_orb(m)) return false;
    if (g.trySeq == seq && g.tryCount >= MAX_TRIES) return false;     // tried, never stuck
    return !m.doc["firmware"]["url"].isNull() && (m.doc["firmware"]["size"] | 0) > 0;
}

// A card file is wanted when it is missing or the wrong size. (Content is checked by hash
// when it is downloaded; re-hashing every file on every check would cost seconds.)
bool wants_file(JsonVariantConst f) {
    if (!sdcard::mounted()) return false;
    const char *path = f["path"] | "";
    const size_t size = f["size"] | 0;
    if (!*path || path[0] != '/' || strstr(path, "..") || size == 0) return false;
    File h = SD.open(path, FILE_READ);
    const bool ok = h && h.size() == size;
    if (h) h.close();
    return !ok;
}
bool wants_files(const Manifest &m) {
    if (!for_this_orb(m)) return false;
    for (JsonVariantConst f : m.doc["files"].as<JsonArrayConst>()) if (wants_file(f)) return true;
    return false;
}

// ---- downloading (update mode only) --------------------------------------------------
// Streams url into sink(buf, n), hashing as it goes. True only if exactly `size` bytes came
// and their SHA-256 is `sha`.
template <class Sink>
bool download(const String &url, size_t size, const char *sha, Sink sink, const char *what) {
    const bool secure = url.startsWith("https://");
    std::unique_ptr<WiFiClientSecure> tls(secure ? new WiFiClientSecure() : nullptr);
    std::unique_ptr<WiFiClient> plain(secure ? nullptr : new WiFiClient());
    if (tls) tls->setInsecure();    // authenticity comes from the signed hash, not the transport
    HTTPClient http;
    http.setTimeout(20000);
    http.setConnectTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http.setUserAgent(ORB_USER_AGENT);
    if (!http.begin(secure ? *tls : *plain, url)) { setStatus("%s: bad address", what); return false; }
    const int code = http.GET();
    if (code != 200) { setStatus("%s: server said %d", what, code); http.end(); return false; }
    const int len = http.getSize();
    if (len >= 0 && (size_t)len != size) { setStatus("%s: size %d, expected %u", what, len, (unsigned)size); http.end(); return false; }

    uint8_t *buf = (uint8_t *)heap_caps_malloc(4096, MALLOC_CAP_SPIRAM);
    if (!buf) { http.end(); setStatus("%s: no memory", what); return false; }
    mbedtls_sha256_context sh;
    mbedtls_sha256_init(&sh);
    mbedtls_sha256_starts(&sh, 0);
    WiFiClient *s = http.getStreamPtr();
    size_t got = 0;
    uint32_t lastData = millis();
    bool ok = true;
    while (got < size) {
        const int avail = s->available();
        if (avail <= 0) {
            if (!http.connected() || millis() - lastData > 20000) { ok = false; break; }
            delay(2);
            continue;
        }
        size_t want = size - got;
        if (want > 4096) want = 4096;
        if ((size_t)avail < want) want = (size_t)avail;
        const int n = s->readBytes(buf, want);
        if (n <= 0) { delay(2); continue; }
        mbedtls_sha256_update(&sh, buf, n);
        if (!sink(buf, (size_t)n)) { ok = false; break; }
        got += (size_t)n;
        lastData = millis();
    }
    uint8_t hash[32];
    mbedtls_sha256_finish(&sh, hash);
    mbedtls_sha256_free(&sh);
    heap_caps_free(buf);
    http.end();
    if (!ok || got != size) { setStatus("%s: download stopped at %u of %u bytes", what, (unsigned)got, (unsigned)size); return false; }
    if (!sha256_hex_eq(hash, sha)) { setStatus("%s: content does not match the manifest", what); return false; }
    return true;
}

bool make_dirs(const String &path) {
    for (int i = 1; i < (int)path.length(); ++i) {
        if (path[i] != '/') continue;
        const String part = path.substring(0, i);
        if (!SD.exists(part) && !SD.mkdir(part)) return false;
    }
    return true;
}

// One card file: download beside it as .new, check, then swap it in. A failure leaves the
// old file (if any) exactly as it was.
bool install_file(JsonVariantConst f) {
    const String path = f["path"] | "";
    const size_t size = f["size"] | 0;
    const String tmp = path + ".new";
    if (!make_dirs(path)) { setStatus("card: cannot make the folder for %s", path.c_str()); return false; }
    File out = SD.open(tmp.c_str(), FILE_WRITE);
    if (!out) { setStatus("card: cannot write %s", tmp.c_str()); return false; }
    const bool ok = download(abs_url(f["url"] | ""), size, f["sha256"] | "",
                             [&](const uint8_t *b, size_t n) { return out.write(b, n) == n; }, path.c_str());
    out.close();
    if (!ok) { SD.remove(tmp.c_str()); return false; }
    if (SD.exists(path.c_str())) SD.remove(path.c_str());
    if (!SD.rename(tmp.c_str(), path.c_str())) { setStatus("card: cannot rename %s", tmp.c_str()); return false; }
    Serial.printf("[update] card file %s installed (%u bytes)\n", path.c_str(), (unsigned)size);
    return true;
}

// The firmware, into the spare slot. Update.end() makes it the one to boot next.
bool install_firmware(const Manifest &m) {
    JsonVariantConst fw = m.doc["firmware"];
    const size_t size = fw["size"] | 0;
    if (!Update.begin(size, U_FLASH)) { setStatus("firmware: spare slot refused %u bytes (%s)", (unsigned)size, Update.errorString()); return false; }
    const bool ok = download(abs_url(fw["url"] | ""), size, fw["sha256"] | "",
                             [](const uint8_t *b, size_t n) { return Update.write((uint8_t *)b, n) == n; }, "firmware");
    if (!ok) { Update.abort(); return false; }
    if (!Update.end(false)) { setStatus("firmware: could not finish (%s)", Update.errorString()); return false; }
    return true;
}

// ---- looks (gift4) ---------------------------------------------------------------------
// The manifest's "looks" is THE set every Orb carries, from the Orb Hub on Kevin's Mac:
//   "looks": [{"slug":"aviator-eyl2","name":"Aviator","check":"<sha256 of its theme.json>",
//              "index":"looks/aviator-eyl2/files.json","index_sha256":"..."}],
//   "remove":   ["old-slug", ...]                  (looks Kevin dropped in the Hub)
//   "replaces": {"old-slug":"new-slug"}            (optional: who takes a removed look's place)
// A look's files.json lists [{"name","size","sha256"}], urls relative to that json. Its own
// SHA-256 is in the signed manifest, so every byte of a look is still tied to Kevin's key.
// A look is wanted when it is missing or its theme.json differs (theme.json carries a hash of
// every file, the same test tools/load_looks.py uses). Only a look named in "remove" is ever
// deleted: a look the recipient added from their phone is theirs and stays. No "looks" key:
// the card's looks are left alone (older manifests).
bool safe_name(const char *s, bool slug) {
    if (!s || !*s || strlen(s) >= (slug ? (size_t)theme_select::MAX_SLUG_LEN : 48)) return false;
    for (const char *p = s; *p; ++p) {
        const char c = *p;
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
                        (!slug && ((c >= 'A' && c <= 'Z') || c == '_' || c == '.'));
        if (!ok) return false;
    }
    return !strstr(s, "..");
}
bool file_sha_eq(const String &path, const char *hex) {
    File f = SD.open(path.c_str(), FILE_READ);
    if (!f) return false;
    uint8_t buf[512];
    mbedtls_sha256_context sh;
    mbedtls_sha256_init(&sh);
    mbedtls_sha256_starts(&sh, 0);
    int n;
    while ((n = f.read(buf, sizeof(buf))) > 0) mbedtls_sha256_update(&sh, buf, n);
    f.close();
    uint8_t h[32];
    mbedtls_sha256_finish(&sh, h);
    mbedtls_sha256_free(&sh);
    return sha256_hex_eq(h, hex);
}
bool look_current(JsonVariantConst l) {
    const char *slug = l["slug"] | "";
    if (!safe_name(slug, true)) return true;              // never act on a name we would not trust
    const String dir = String("/themes/") + slug;
    return SD.exists((dir + "/_installed").c_str()) && file_sha_eq(dir + "/theme.json", l["check"] | "");
}
bool listed(const Manifest &m, const char *slug) {
    for (JsonVariantConst l : m.doc["looks"].as<JsonArrayConst>()) if (!strcmp(l["slug"] | "", slug)) return true;
    return false;
}
bool dropped(const Manifest &m, const char *slug) {
    if (listed(m, slug)) return false;                     // listed wins, whatever "remove" says
    for (JsonVariantConst r : m.doc["remove"].as<JsonArrayConst>()) if (!strcmp(r | "", slug)) return true;
    return false;
}
bool installed_and_dropped(const Manifest &m, const char *slug) {
    if (!safe_name(slug, true) || listed(m, slug)) return false;   // listed wins, whatever "remove" says
    return SD.exists((String("/themes/") + slug + "/_installed").c_str());
}
// How many looks to add or replace, and how many to remove.
bool wants_looks(const Manifest &m, int *addN = nullptr, int *delN = nullptr) {
    if (!sdcard::mounted() || m.doc["looks"].isNull() || !for_this_orb(m)) return false;
    int add = 0, del = 0;
    for (JsonVariantConst l : m.doc["looks"].as<JsonArrayConst>()) if (!look_current(l)) ++add;
    // Dropped looks come from the manifest's "remove" list, checked by name on the card, NOT
    // from listing the card's /themes folder: theme_select::listInstalled() never returned
    // when called here, under the card lock, on the loop task (2026-12-12 trace; froze the
    // gift4 test Orb twice). Only a look named in "remove" is ever deleted anyway.
    for (JsonVariantConst r : m.doc["remove"].as<JsonArrayConst>()) if (installed_and_dropped(m, r | "")) ++del;
    if (addN) *addN = add;
    if (delN) *delN = del;
    return add || del;
}
bool install_look(JsonVariantConst l) {
    const char *slug = l["slug"] | "";
    const String dir = String("/themes/") + slug;
    const String base_url = abs_url(l["index"] | "");
    const String root = base_url.substring(0, base_url.lastIndexOf('/') + 1);
    // Its file list, checked against the signed manifest.
    String idx;
    if (!download(base_url, (size_t)(l["index_size"] | 0), l["index_sha256"] | "",
                  [&](const uint8_t *b, size_t n) { idx.concat((const char *)b, n); return true; }, slug)) return false;
    JsonDocument d;
    if (deserializeJson(d, idx)) { setStatus("%s: file list unreadable", slug); return false; }
    if (!make_dirs(dir + "/x")) { setStatus("%s: cannot make its folder", slug); return false; }
    SD.remove((dir + "/_installed").c_str());               // invisible until every file is in
    for (JsonVariantConst f : d.as<JsonArrayConst>()) {
        const char *name = f["name"] | "";
        if (!safe_name(name, false) || !strcmp(name, "_installed")) continue;
        const String path = dir + "/" + name;
        if (SD.exists(path.c_str()) && file_sha_eq(path, f["sha256"] | "")) continue;   // already right
        File out = SD.open(path.c_str(), FILE_WRITE);
        if (!out) { setStatus("%s: cannot write %s", slug, name); return false; }
        const bool ok = download(root + name, (size_t)(f["size"] | 0), f["sha256"] | "",
                                 [&](const uint8_t *b, size_t n) { return out.write(b, n) == n; }, name);
        out.close();
        if (!ok) return false;
        delay(1);
    }
    File mk = SD.open((dir + "/_installed").c_str(), FILE_WRITE);
    if (!mk) return false;
    mk.print("installed\n");
    mk.close();
    ulog("look %s installed (%s)", slug, (const char *)(l["name"] | ""));
    return true;
}
// Remove first (frees room under the 32-look limit), then add. A worn look that is going
// away hands over to its replacement before it is removed, so nobody wakes to a blank face.
void install_looks(const Manifest &m, int &added, int &removed, int &failed) {
    added = removed = failed = 0;
    if (!sdcard::mounted() || m.doc["looks"].isNull() || !for_this_orb(m)) return;
    Preferences p;
    p.begin("capsuleradar", true);
    String worn = p.getString("themeSlug", "");
    p.end();
    if (worn.length() && dropped(m, worn.c_str())) {
        String next = (const char *)(m.doc["replaces"][worn.c_str()] | "");
        if (!next.length() || !listed(m, next.c_str())) next = (const char *)(m.doc["looks"][0]["slug"] | "");
        Preferences w;
        w.begin("capsuleradar", false);
        w.putString("themeSlug", next);
        w.end();
        ulog("worn look %s is being removed: now wearing %s", worn.c_str(), next.c_str());
    }
    // From the "remove" list by name, not by listing /themes (see wants_looks).
    for (JsonVariantConst r : m.doc["remove"].as<JsonArrayConst>()) {
        const char *slug = r | "";
        if (!installed_and_dropped(m, slug)) continue;
        if (theme_select::removeInstalled(slug)) { ++removed; ulog("look %s removed", slug); }
        else ulog("look %s could not be removed", slug);
    }
    for (JsonVariantConst l : m.doc["looks"].as<JsonArrayConst>()) {
        if (look_current(l)) continue;
        ulog("installing look %s", (const char *)(l["slug"] | "?"));
        if (install_look(l)) ++added; else { ++failed; ulog("look %s FAILED: %s", (const char *)(l["slug"] | "?"), s_status); }
    }
}

// ---- update mode -----------------------------------------------------------------------
void finish(const char *result) {
    ulog("result: %s", result);
    g.pending = 0;
    g.lastResult = result;
    save();
    Serial.printf("[update] update mode done: %s. Restarting.\n", result);
    Serial.flush();
    delay(300);
    ESP.restart();
}

// Can we open a plain connection to the update site, and to the internet? Logged only; it
// separates "nothing gets out" from "the site's host is unreachable" from "HTTP went wrong".
void probe(const char *what, const String &host, uint16_t port) {
    WiFiClient c;
    const uint32_t t = millis();
    const int ok = c.connect(host.c_str(), port, 4000);
    ulog("probe %s (%s:%u): %s in %u ms", what, host.c_str(), (unsigned)port, ok ? "connected" : "FAILED",
         (unsigned)(millis() - t));
    c.stop();
}
void probe_connections() {
    String b = base();                                   // scheme://host[:port]/path
    const bool secure = b.startsWith("https://");
    b = b.substring(b.indexOf("://") + 3);
    String host = b.substring(0, b.indexOf('/'));
    uint16_t port = secure ? 443 : 80;
    const int colon = host.indexOf(':');
    if (colon >= 0) { port = (uint16_t)host.substring(colon + 1).toInt(); host = host.substring(0, colon); }
    probe("update site", host, port);
    probe("gateway", WiFi.gatewayIP().toString(), 80);
    probe("internet", "1.1.1.1", 80);
}

void run_update_mode() {
    Serial.println("[update] update mode: the screen stays dark until this finishes");
    // Join the STRONGEST access point with our network's name, as main.cpp's setup does.
    // Without this, on a mesh (Kevin's Deco) the first unit heard wins, often a distant one
    // that nothing can reach (main.cpp, 2026-12-01). Second test, 2026-12-12: update mode got
    // an address but could not reach the Mac three times running, while normal mode always could.
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
    WiFi.mode(WIFI_STA);
    // Radio power-save off, as main.cpp does once connected (a mains-powered desk gadget).
    // Third test: an address and a -45 dBm signal, yet nothing reached the Mac.
    WiFi.setSleep(false);
    if (sdcard::mounted() && SD.exists(UPDATE_LOG)) {      // keep the log small: last run only
        File f = SD.open(UPDATE_LOG, FILE_READ);
        const bool big = f && f.size() > 16 * 1024;
        if (f) f.close();
        if (big) SD.remove(UPDATE_LOG);
    }
    ulog("---- update mode, running %s seq %u, site %s", FW_VERSION, (unsigned)FW_UPDATE_SEQ, base().c_str());
    WiFi.begin();                                   // the network saved in NVS
    const uint32_t t0 = millis();
    // Joined is not enough: the first test (2026-12-12) asked for the manifest the moment the
    // link came up, before the router had handed out an address, and every request died
    // without leaving the Orb. Wait for an address, then a moment more for the network to settle.
    while ((WiFi.status() != WL_CONNECTED || (uint32_t)WiFi.localIP() == 0) && millis() - t0 < 40000) delay(200);
    if (WiFi.status() != WL_CONNECTED || (uint32_t)WiFi.localIP() == 0) { finish("no Wi-Fi in update mode; will try again"); return; }
    WiFi.setSleep(false);
    delay(1500);
    const uint32_t joinMs = millis() - t0;
    ulog("joined %s: address %s, gateway %s, mask %s, dns %s, signal %d dBm via %s, in %u ms",
         WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.gatewayIP().toString().c_str(),
         WiFi.subnetMask().toString().c_str(), WiFi.dnsIP().toString().c_str(), (int)WiFi.RSSI(),
         WiFi.BSSIDstr().c_str(), (unsigned)joinMs);
    probe_connections();

    // Keep trying for about three minutes before giving up for tonight: the fourth test
    // (2026-12-12) reached the router and the internet at once, but a computer on the same
    // network did not answer for the first ~45 s after the Orb restarted. Nobody watches a
    // dark clock at 3 a.m., so patience costs nothing.
    static const uint16_t WAIT_S[] = {3, 5, 10, 15, 20, 30, 40, 50};
    constexpr int TRIES = (int)(sizeof(WAIT_S) / sizeof(WAIT_S[0])) + 1;
    Manifest m;
    bool got = false;
    for (int attempt = 1; attempt <= TRIES && !got; ++attempt) {
        got = fetch_manifest(m);
        ulog("manifest try %d: %s", attempt, got ? "verified" : s_status);
        if (!got) {                                       // what HTTP itself says, for the log
            const String u = base() + "manifest.json";
            if (u.startsWith("http://")) {
                WiFiClient c; HTTPClient h;
                h.setConnectTimeout(5000); h.setTimeout(8000);
                if (h.begin(c, u)) {
                    const int code = h.GET();
                    ulog("  direct GET: %d %s, size %d", code, code < 0 ? HTTPClient::errorToString(code).c_str() : "", h.getSize());
                    h.end();
                }
            }
        }
        if (!got && attempt < TRIES) { m.doc.clear(); if (m.raw) { heap_caps_free(m.raw); m.raw = nullptr; } delay(WAIT_S[attempt - 1] * 1000UL); }
    }
    if (!got) {
        char r[200];
        snprintf(r, sizeof(r), "%s (update mode: address %s after %u ms, signal %d dBm via %s, %d tries)", s_status,
                 WiFi.localIP().toString().c_str(), (unsigned)joinMs, (int)WiFi.RSSI(), WiFi.BSSIDstr().c_str(), TRIES);
        finish(r); return;
    }

    // Card files first, so a new firmware finds everything it needs the moment it starts.
    int filesDone = 0, filesFailed = 0;
    if (for_this_orb(m)) {
        for (JsonVariantConst f : m.doc["files"].as<JsonArrayConst>()) {
            if (!wants_file(f)) continue;
            if (install_file(f)) ++filesDone; else ++filesFailed;
            delay(1);
        }
    }
    if (filesFailed) { char r[200]; snprintf(r, sizeof(r), "card files: %d failed (%s)", filesFailed, s_status); finish(r); return; }

    // Then the looks (gift4), before any firmware: a look that fails stays invisible and is
    // tried again next time; the firmware step does not depend on it.
    int lAdd = 0, lDel = 0, lFail = 0;
    install_looks(m, lAdd, lDel, lFail);

    if (!wants_firmware(m)) {
        char r[200]; snprintf(r, sizeof(r), "card files: %d; looks: %d added, %d removed%s; firmware already current",
                              filesDone, lAdd, lDel, lFail ? ", some FAILED (retried next time)" : "");
        finish(r); return;
    }
    const uint32_t seq = m.doc["seq"] | 0;
    if (!install_firmware(m)) { finish(s_status); return; }
    // Counted only once the new build is fully written and set to start: a download that a
    // power cut or a dropped connection stopped is not a try (test, 2026-12-12). finish()
    // saves this before the restart into the new build.
    if (g.trySeq == seq) ++g.tryCount; else { g.trySeq = seq; g.tryCount = 1; }
    char r[160];
    snprintf(r, sizeof(r), "installed %s (seq %u), try %u; restarting into it", (const char *)(m.doc["version"] | "?"),
             (unsigned)seq, (unsigned)g.tryCount);
    finish(r);
}

// ---- confirming a new build ------------------------------------------------------------
bool read_pending_verify() {
    esp_ota_img_states_t st;
    const esp_partition_t *run = esp_ota_get_running_partition();
    return run && esp_ota_get_state_partition(run, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
}
bool pending_verify() { return s_proving; }
// Kept once it has run CONFIRM_MIN_MS and either reached the update site (so the way to
// the NEXT update is proven) or run CONFIRM_ALONE_MS (no internet tonight is not the new
// build's fault). Until then a crash or restart sends the Orb back to the old build.
void confirm_if_due() {
    static bool done = false;
    if (done) return;
    if (!pending_verify()) { done = true; return; }
    const uint32_t up = millis();
    if (up < CONFIRM_MIN_MS) return;
    if (!s_reachedSite && up < CONFIRM_ALONE_MS) return;
    if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        done = true;
        s_proving = false;
        g.trySeq = 0; g.tryCount = 0; save();
        setStatus("this build (%s) is confirmed and kept", FW_VERSION);
    }
}

// ---- when to install ------------------------------------------------------------------
bool local_now(struct tm &t) {
    const time_t now = time(nullptr);
    if (now < 1700000000) return false;             // clock not set yet
    localtime_r(&now, &t);
    return true;
}
// Nothing the person is counting on may be interrupted.
bool safe_to_restart(char *why, size_t n) {
    if (orb_alarm::ringing() || orb_alarm::snoozed()) { snprintf(why, n, "alarm ringing or snoozed"); return false; }
    const orb_timer::State ts = orb_timer::state();
    if (ts == orb_timer::RUNNING || ts == orb_timer::RINGING) { snprintf(why, n, "kitchen timer running"); return false; }
    const orb_alarm::Settings &a = orb_alarm::settings();
    struct tm t;
    if (a.on && local_now(t)) {
        int d = (a.hour * 60 + a.minute) - (t.tm_hour * 60 + t.tm_min);
        if (d < 0) d += 24 * 60;
        if (d < 30 || d > 24 * 60 - 10) { snprintf(why, n, "alarm due within 30 minutes"); return false; }
    }
    return true;
}

void check(bool manual, bool installNow) {
    Manifest m;
    if (!fetch_manifest(m)) return;
    s_seenSeq = m.doc["seq"] | 0;
    s_seenVersion = (const char *)(m.doc["version"] | "");
    s_seenWantsFw = wants_firmware(m);
    // The card is shared with the audio task (a chime streams from it), and the SD library is
    // not thread safe: look at it only while holding its lock. Busy for 3 s: try next hour.
    if (!theme_sd::try_lock(3000)) { setStatus("card busy (a chime playing?); will check again"); return; }
    s_seenWantsFiles = wants_files(m);
    s_seenWantsLooks = wants_looks(m);
    theme_sd::unlock();
    // confirm_if_due() is the loop task's job (tick), not this task's: it writes the chip's
    // update state, and two tasks must not do that at once. It runs within a moment of this
    // check reaching the site, so a new build is kept just as soon as before.
    if (pending_verify()) { setStatus("new build still proving itself; no install yet"); return; }
    if (!s_seenWantsFw && !s_seenWantsFiles && !s_seenWantsLooks) {
        setStatus("up to date (this %s seq %u; site seq %u%s)", FW_VERSION, (unsigned)FW_UPDATE_SEQ, (unsigned)s_seenSeq,
                  for_this_orb(m) ? "" : ", not for this Orb");
        return;
    }
    struct tm t;
    const bool night = local_now(t) && t.tm_hour >= NIGHT_FROM && t.tm_hour < NIGHT_TO;
    if (!installNow && !night) {
        setStatus("update ready (%s); will install tonight", s_seenWantsFw ? s_seenVersion.c_str() : s_seenWantsLooks ? "looks" : "card files");
        return;
    }
    char why[64];
    if (!safe_to_restart(why, sizeof(why))) { setStatus("update ready, waiting: %s", why); return; }
    setStatus("installing %s: restarting into update mode", s_seenWantsFw ? s_seenVersion.c_str() : s_seenWantsLooks ? "looks" : "card files");
    g.pending = 1;
    save();
    // The restart itself happens on the loop task (tick), so it never cuts off a screen or a
    // card write half done on that task.
    s_restartAtMs = millis() + 500;
    s_restartPending = true;
}

// ---- running a check without holding the screen (2026-12-17) ---------------------------
// A check fetches the manifest from GitHub over HTTPS. On the loop task that froze the
// screen, the knob and every web page for as long as it took (seconds; much longer when the
// internet is slow), which the Orb Hub had to wait out. It now runs on a short-lived task of
// its own. Same stack as the loop task (8 KB of internal memory), taken only while the check
// runs and given back when it ends. If even that cannot be had, the check runs on the loop
// task the old way: an update that is a little slower beats one that never happens.
constexpr uint32_t CHECK_STACK = 8192;
struct CheckJob { bool manual, install, dayRetry; };
CheckJob s_job;

void run_job(const CheckJob &j) {
    check(j.manual, j.install);
    // By day an unreachable site is retried only every six hours (the check used to hold the
    // screen; it still costs memory and a TLS connection). Decided here, after the check,
    // because only now is it known whether the site was reached.
    if (j.dayRetry && !s_reachedSite) s_nextCheckMs = millis() + DAY_RETRY_MS;
}
void check_task(void *) {
    run_job(s_job);
    Serial.printf("[update] check finished; its task used %u of %u bytes of stack\n",
                  (unsigned)(CHECK_STACK - uxTaskGetStackHighWaterMark(nullptr)), (unsigned)CHECK_STACK);
    s_checking = false;
    vTaskDelete(nullptr);
}
void start_check(bool manual, bool install, bool dayRetry) {
    s_job = {manual, install, dayRetry};
    s_checking = true;
    // Core 0 with the Wi-Fi stack and the flights task; the screen and knob are on core 1.
    if (xTaskCreatePinnedToCore(check_task, "updcheck", CHECK_STACK, nullptr, 1, nullptr, 0) == pdPASS) return;
    Serial.println("[update] no memory for the check task; checking on the loop task");
    run_job(s_job);
    s_checking = false;
}

}  // namespace

// ---- public ---------------------------------------------------------------------------
void boot_hook() {
    load();
    s_proving = read_pending_verify();
    const esp_partition_t *run = esp_ota_get_running_partition();
    Serial.printf("[update] %s seq %u in slot %s%s; last update: %s\n", FW_VERSION, (unsigned)FW_UPDATE_SEQ,
                  run ? run->label : "?", pending_verify() ? " (new, proving itself)" : "",
                  g.lastResult.length() ? g.lastResult.c_str() : "none");
    // Back on an older build after installing trySeq: the new one did not stick (rolled back).
    if (g.trySeq && FW_UPDATE_SEQ < g.trySeq && esp_ota_get_last_invalid_partition())
        Serial.printf("[update] seq %u did not stick (try %u of %d)\n", (unsigned)g.trySeq, (unsigned)g.tryCount, MAX_TRIES);
    if (FW_UPDATE_SEQ >= g.trySeq && g.trySeq && !pending_verify()) { g.trySeq = 0; g.tryCount = 0; save(); }
    if (g.pending) {
        if (pending_verify()) {               // never update from an unconfirmed build
            g.pending = 0; save();
            return;
        }
        // Cleared BEFORE starting, so that if update mode itself ever crashed, the next boot
        // is an ordinary one rather than a loop back into update mode.
        g.pending = 0; save();
        run_update_mode();                    // always restarts
    }
}

void tick() {
    const uint32_t now = millis();
#ifdef ORB_TEST_CRASH_AFTER_MS
    // TEST BUILDS ONLY: a deliberately broken release, to prove the rollback. Never in a real one.
    if (now > ORB_TEST_CRASH_AFTER_MS) { Serial.println("[update] TEST: crashing on purpose"); Serial.flush(); abort(); }
#endif
    if (s_restartPending && (int32_t)(now - s_restartAtMs) >= 0) ESP.restart();   // asked for by a check
    confirm_if_due();
    if (s_checking || s_restartPending) return;    // one check at a time; a button press waits its turn
    if (s_checkNow || s_installNow) {
        const bool inst = s_installNow;
        s_checkNow = s_installNow = false;
        s_nextCheckMs = now + RECHECK_MS;
        if (WiFi.status() == WL_CONNECTED) start_check(true, inst, false); else setStatus("no Wi-Fi");
        return;
    }
    if ((int32_t)(now - s_nextCheckMs) < 0) return;
    s_nextCheckMs = now + RECHECK_MS;
    if (WiFi.status() != WL_CONNECTED) return;
    // Outside the night window: one check after power-up (to confirm a new build and show
    // what is waiting). Inside it: once a night.
    // Inside it: every hour (three tries a night, so one that had to wait for an alarm or a
    // dropped connection gets another chance).
    // By day an unreachable site is retried only every six hours (run_job). At night nobody
    // is watching the clock.
    struct tm t;
    const bool night = local_now(t) && t.tm_hour >= NIGHT_FROM && t.tm_hour < NIGHT_TO;
    if (night || !s_reachedSite) start_check(false, false, !night);
}

// Called from the loop task only (settings page, logs): a stable copy.
const char *status_line() {
    static char copy[sizeof(s_status)];
    status_copy(copy, sizeof(copy));
    return copy;
}

void register_web(WebServer &web) {
    web.on("/ota", HTTP_GET, [&web]() {
        const esp_partition_t *run = esp_ota_get_running_partition();
        String h;
        h.reserve(2000);
        h += F("<!doctype html><meta name=viewport content='width=device-width'><title>Orb updates</title>"
               "<style>body{font:16px -apple-system,sans-serif;background:#111;color:#eee;margin:24px;max-width:560px}"
               "button{font-size:17px;padding:10px 16px;margin:6px 6px 6px 0;border-radius:8px;border:0}"
               "code{color:#9affc8}td{padding:3px 10px 3px 0;vertical-align:top}</style><h2>Wi-Fi updates</h2><table>");
        h += "<tr><td>This Orb</td><td><code>" + WiFi.macAddress() + "</code></td></tr>";
        h += "<tr><td>Running</td><td>" FW_VERSION " (seq " + String(FW_UPDATE_SEQ) + ") in slot " + String(run ? run->label : "?");
        h += pending_verify() ? " &mdash; new, proving itself" : "";
        char st[sizeof(s_status)];
        status_copy(st, sizeof(st));
        h += "</td></tr><tr><td>Status</td><td>" + String(st) + (s_checking ? " (checking now&hellip;)" : "") + "</td></tr>";
        h += "<tr><td>Last update</td><td>" + (g.lastResult.length() ? g.lastResult : String("none")) + "</td></tr>";
        h += "<tr><td>Update site</td><td><code>" + base() + "</code></td></tr></table>";
        h += F("<form method=post action=/ota/check><button>Check now</button></form>"
               "<form method=post action=/ota/install onsubmit=\"return confirm('Install now? The Orb restarts, the screen stays dark for about a minute, then it comes back.')\">"
               "<button style='background:#e9b44c'>Install now (if one is waiting)</button></form>"
               "<p style='color:#999;font-size:14px'>Updates install by themselves between 2 and 5 at night. "
               "Only updates signed with Kevin's key are accepted.</p>");
        web.send(200, "text/html", h);
    });
    web.on("/ota/status", HTTP_GET, [&web]() {
        const esp_partition_t *run = esp_ota_get_running_partition();
        JsonDocument d;
        d["mac"] = WiFi.macAddress();
        d["version"] = FW_VERSION;
        d["seq"] = FW_UPDATE_SEQ;
        d["slot"] = run ? run->label : "?";
        d["proving"] = pending_verify();
        char st[sizeof(s_status)];
        status_copy(st, sizeof(st));
        d["status"] = st;
        d["checking"] = (bool)s_checking;          // 2026-12-17: tools wait until this is false
        d["crash_saved"] = crash_report::saved();  // 2026-12-17: theorb.local/crash has one
        d["last"] = g.lastResult;
        d["site"] = base();
        d["site_seq"] = s_seenSeq;
        d["wants_firmware"] = s_seenWantsFw;
        d["wants_files"] = s_seenWantsFiles;
        d["wants_looks"] = s_seenWantsLooks;
        String out;
        serializeJson(d, out);
        web.send(200, "application/json", out);
    });
    web.on("/ota/log", HTTP_GET, [&web]() {
        File f = sdcard::mounted() ? SD.open(UPDATE_LOG, FILE_READ) : File();
        if (!f) { web.send(200, "text/plain", "no update-mode log yet"); return; }
        web.streamFile(f, "text/plain");
        f.close();
    });
    web.on("/ota/check", HTTP_POST, [&web]() {
        s_checkNow = true;
        web.sendHeader("Location", "/ota");
        web.send(303);
    });
    web.on("/ota/install", HTTP_POST, [&web]() {
        s_installNow = true;
        web.sendHeader("Location", "/ota");
        web.send(303);
    });
    // Testing: point this Orb at another update site (e.g. the Mac). Signed manifests only,
    // wherever they come from. An empty url goes back to the default.
    web.on("/ota/site", HTTP_POST, [&web]() {
        if (s_checking) { web.send(409, "text/plain", "a check is running; try again in a minute"); return; }
        String u = web.arg("url");
        u.trim();
        if (u.length() && !(u.startsWith("http://") || u.startsWith("https://"))) { web.send(400, "text/plain", "url must start with http:// or https://"); return; }
        g.base = u; save();
        s_reachedSite = false;
        web.send(200, "text/plain", "update site: " + base());
    });
}

}  // namespace orb_update
