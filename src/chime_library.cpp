#include "chime_library.h"

#include "audio.h"
#include "theme_sd.h"
#include "theme_select.h"
#include "theme_style.h"   // this fork: Match the look asks the worn look's manifest

#ifdef ARDUINO
#include <Arduino.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include "orb_time.h"   // this fork: the hour, for the Bell tower's strikes
#include <SD.h>
#endif

#include <stdio.h>
#include <string.h>

namespace {

// No ceiling at all any more, and that is the point. Chimes are STREAMED off the card rather
// than loaded, so the only thing a length costs is the seconds it takes to play. The limit
// existed because the whole file was held in memory, and on a chip where the clock alone takes
// two and a half megabytes there is no length that is both generous and safe. Somebody wanting
// a cuckoo clock, or a full Westminster with twelve strikes, can have one.

struct Entry {
    char slug[theme_select::MAX_SLUG_LEN];   // "" for a built-in
    char name[40];
    int  builtin;                            // index into the flash library, -1 a theme's, or MATCH
};

// This fork, 2026-12-07: "Match the look". Not a sound of its own but a rule: the worn look's
// chime if it ships one, otherwise the first built-in (the Bell tower). Resolved at the moment
// it rings, so changing looks changes the chime with nothing else to do.
constexpr int MATCH = -2;

Entry  s_list[theme_select::MAX_THEMES + 4];
int    s_count = 0;
int    s_sel   = 0;

#ifdef ARDUINO
constexpr const char *NVS_NS  = "capsuleradar";
// The identity, not the index. "b:<n>" is a built-in, "t:<slug>" is a theme's, "m:" is
// Match the look (this fork).
constexpr const char *NVS_KEY = "chimeSel";
#endif

// This fork, 2026-12-07: the hour gong after the chime, and a quiet stretch of the night with
// no chime at all. Both belong to the device, like the chime itself. Defaults: gong on, quiet
// on from 10 PM to 7 AM (Kevin).
bool s_gong = true;
bool s_quietOn = true;
int  s_quietFrom = 22, s_quietTo = 7;

// A theme's display name, out of its own theme.json. Falls back to the slug, which is ugly but
// never wrong; a picker listing "modern-2th5" is worse than one listing "Modern" and far
// better than one listing nothing.
void theme_name(const char *slug, char *out, size_t outLen) {
    snprintf(out, outLen, "%s", slug);
#ifdef ARDUINO
    char path[64];
    snprintf(path, sizeof(path), "/themes/%s/theme.json", slug);
    File f = SD.open(path, FILE_READ);
    if (!f) return;
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return;
    const char *n = doc["name"].as<const char *>();
    if (n && *n) snprintf(out, outLen, "%s", n);
#endif
}

// Does this theme ship a chime? Read from its own manifest rather than by probing for the
// file, for the reason every other loader on this device does: a push never deletes from the
// card, so a chime.pcm from an older push of the same theme outlives the design that wanted
// it, and offering it would be listing a sound the theme has already dropped.
bool theme_has_chime(const char *slug) {
#ifdef ARDUINO
    char path[64];
    snprintf(path, sizeof(path), "/themes/%s/theme.json", slug);
    File f = SD.open(path, FILE_READ);
    if (!f) return false;
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err) return false;
    for (JsonVariantConst v : doc["assets"].as<JsonArrayConst>()) {
        const char *a = v.as<const char *>();
        if (a && !strcmp(a, "chime.pcm")) return true;
    }
#else
    (void)slug;
#endif
    return false;
}

// Nothing to load. A built-in needs its index handed to the flash player; a theme's is read
// off the card at the moment it rings.
void load_selected() {
    if (s_sel < 0 || s_sel >= s_count) return;
    if (s_list[s_sel].builtin == MATCH) return;   // resolved as it rings
    const Entry &e = s_list[s_sel];
    if (e.builtin >= 0) audio_set_chime(e.builtin);
}

void path_for(const Entry &e, char *out, size_t outLen) {
    snprintf(out, outLen, "/themes/%s/chime.pcm", e.slug);
}

void save() {
#ifdef ARDUINO
    if (s_sel < 0 || s_sel >= s_count) return;
    char id[48];
    const Entry &e = s_list[s_sel];
    if (e.builtin == MATCH)  snprintf(id, sizeof(id), "m:");
    else if (e.builtin >= 0) snprintf(id, sizeof(id), "b:%d", e.builtin);
    else                     snprintf(id, sizeof(id), "t:%s", e.slug);
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putString(NVS_KEY, id);
    p.end();
#endif
}

// Find the stored identity in the list that exists NOW. A theme that has been deleted since is
// simply not there, and the first built-in stands in rather than silence on the hour.
int restore_index() {
#ifdef ARDUINO
    Preferences p;
    if (!p.begin(NVS_NS, true)) return 0;
    String id = p.getString(NVS_KEY, "");
    p.end();
    if (id.length() == 0) return 0;
    if (id.startsWith("b:")) {
        const int n = id.substring(2).toInt();
        for (int i = 0; i < s_count; ++i) if (s_list[i].builtin == n) return i;
    } else if (id.startsWith("m:")) {
        for (int i = 0; i < s_count; ++i) if (s_list[i].builtin == MATCH) return i;
    } else if (id.startsWith("t:")) {
        const char *want = id.c_str() + 2;
        for (int i = 0; i < s_count; ++i) if (!strcmp(s_list[i].slug, want)) return i;
    }
    Serial.printf("[chime] saved choice \"%s\" is not installed; falling back\n", id.c_str());
#endif
    return 0;
}

void build() {
    s_count = 0;
    // Flash first, so the device always has something to ring with even on a card that holds
    // no themes at all.
    const int builtins = audio_chime_count();
    for (int i = 0; i < builtins && s_count < (int)(sizeof(s_list) / sizeof(s_list[0])); ++i) {
        Entry &e = s_list[s_count++];
        e.slug[0] = '\0';
        e.builtin = i;
        snprintf(e.name, sizeof(e.name), "%s", audio_chime_name(i));
    }
    // This fork: Match the look, straight after the built-ins.
    if (s_count < (int)(sizeof(s_list) / sizeof(s_list[0]))) {
        Entry &e = s_list[s_count++];
        e.slug[0] = '\0';
        e.builtin = MATCH;
        snprintf(e.name, sizeof(e.name), "Match the look");
    }
    char slugs[theme_select::MAX_THEMES][theme_select::MAX_SLUG_LEN];
    const int n = theme_select::listInstalled(slugs);
    for (int i = 0; i < n && s_count < (int)(sizeof(s_list) / sizeof(s_list[0])); ++i) {
        if (!theme_has_chime(slugs[i])) continue;
        Entry &e = s_list[s_count++];
        snprintf(e.slug, sizeof(e.slug), "%s", slugs[i]);
        e.builtin = -1;
        theme_name(slugs[i], e.name, sizeof(e.name));
    }
}

}  // namespace

void chime_library::begin() {
    loadSoundPrefs();   // this fork
    build();
    s_sel = restore_index();
    load_selected();
#ifdef ARDUINO
    Serial.printf("[chime] %d available, playing \"%s\"\n", s_count, name(s_sel));
#endif
}

void chime_library::rescan() {
    // The identity is re-found in the rebuilt list, so installing an unrelated theme cannot
    // silently move somebody's chime to a different one.
    build();
    s_sel = restore_index();
    load_selected();
}

int chime_library::count() { return s_count; }

const char *chime_library::name(int idx) {
    if (idx < 0 || idx >= s_count) return "";
    return s_list[idx].name;
}

// This fork: the phone app's alarm sounds are each look's chime, named by look (phone_page.cpp).
const char *chime_library::slug(int idx) {
    if (idx < 0 || idx >= s_count) return "";
    return s_list[idx].slug;
}

int chime_library::selected() { return s_sel; }

void chime_library::select(int idx) {
    if (idx < 0 || idx >= s_count) return;
    s_sel = idx;
    save();
    load_selected();
}

// This fork: the Bell tower strikes the hour, one at 1 o'clock to twelve at 12.
static int strikes_for(int hour) {
#ifdef ARDUINO
    if (hour < 0) { struct tm ti; hour = orb_local_time(&ti) ? ti.tm_hour : 3; }
#else
    if (hour < 0) hour = 3;
#endif
    const int h = hour % 12;
    return h ? h : 12;
}

// This fork: which sound an entry rings NOW. A built-in's index, or a card path in `path`.
// Match the look is the worn look's chime when it ships one, otherwise the Bell tower.
static int resolve(const Entry &e, char *path, size_t pathLen) {
    path[0] = '\0';
    if (e.builtin >= 0) return e.builtin;
    if (e.builtin == MATCH) {
        const char *worn = theme_select::activeSlug();
        // The worn look's manifest, already in memory: no card read at the top of the hour
        // (the card is shared, and play_file is the one reader that takes its lock).
        if (worn && *worn && theme_style::hasAsset("chime.pcm")) {
            snprintf(path, pathLen, "/themes/%s/chime.pcm", worn);
            return -1;
        }
        return 0;
    }
    path_for(e, path, pathLen);
    return -1;
}

// The hour gong: how many strikes go with this hour, or none when the gong is switched off.
static int gong_for(int hour) { return s_gong ? strikes_for(hour) : 0; }

void chime_library::preview(int idx) {
    if (idx < 0 || idx >= s_count) return;
    // Streamed, so scrolling the picker costs nothing but the reads, and there is no buffer
    // to keep alive or free under a task that might still be reading it.
    char path[64];
    const int b = resolve(s_list[idx], path, sizeof(path));
    if (b >= 0) { audio_set_chime_strikes(gong_for(-1)); audio_preview_chime(b); return; }
    audio_play_file(path, true, gong_for(-1));
}

void chime_library::playSelected(int hour) {
    if (s_sel < 0 || s_sel >= s_count) return;
    char path[64];
    const int b = resolve(s_list[s_sel], path, sizeof(path));
    if (b >= 0) { audio_set_chime(b); audio_set_chime_strikes(gong_for(hour)); audio_play(AUDIO_CHIME); return; }
    audio_play_file(path, false, gong_for(hour));
}

// ---- this fork: the gong and quiet hours ------------------------------------------------------

static void save_sound_prefs() {
#ifdef ARDUINO
    Preferences p;
    if (!p.begin(NVS_NS, false)) return;
    p.putBool("gongOn", s_gong);
    p.putBool("quietOn", s_quietOn);
    p.putUChar("quietFrom", (uint8_t)s_quietFrom);
    p.putUChar("quietTo", (uint8_t)s_quietTo);
    p.end();
#endif
}

void chime_library::loadSoundPrefs() {
#ifdef ARDUINO
    Preferences p;
    if (!p.begin(NVS_NS, true)) return;
    s_gong      = p.getBool("gongOn", true);
    s_quietOn   = p.getBool("quietOn", true);
    s_quietFrom = p.getUChar("quietFrom", 22) % 24;
    s_quietTo   = p.getUChar("quietTo", 7) % 24;
    p.end();
#endif
}

bool chime_library::gongOn() { return s_gong; }
void chime_library::setGong(bool on) { s_gong = on; save_sound_prefs(); }

bool chime_library::quietOn()   { return s_quietOn; }
int  chime_library::quietFrom() { return s_quietFrom; }
int  chime_library::quietTo()   { return s_quietTo; }
void chime_library::setQuiet(bool on, int from, int to) {
    s_quietOn = on;
    if (from >= 0 && from < 24) s_quietFrom = from;
    if (to >= 0 && to < 24)     s_quietTo = to;
    save_sound_prefs();
}

// Quiet from `from` o'clock up to (not including) `to` o'clock, across midnight when from > to:
// 22 to 7 silences 10 PM through 6 AM, and 7 AM rings. Equal hours mean no quiet stretch.
bool chime_library::isQuiet(int hour) {
    if (!s_quietOn || s_quietFrom == s_quietTo || hour < 0) return false;
    if (s_quietFrom < s_quietTo) return hour >= s_quietFrom && hour < s_quietTo;
    return hour >= s_quietFrom || hour < s_quietTo;
}
