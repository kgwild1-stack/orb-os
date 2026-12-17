// The phone app's page and JSON API. See phone_page.h.
#ifdef ARDUINO
#include "phone_page.h"
#include "phone_page_data.h"   // PHONE_PAGE (gzipped web/phone/index.html)
#include "phone_icon_data.h"   // PHONE_ICON (180x180 PNG for the Home Screen)
#include "alarm.h"
#include "orb_timer.h"
#include "net_presence.h"
#include "app_shell.h"
#include "display.h"
#include "phone_qr.h"         // this fork: phoneOpened() when the page loads
#include <Preferences.h>
#include "alarm_sound.h"
#include "chime_library.h"
#include "config.h"
#include "theme_sd.h"
#include "theme_select.h"
#include "theme_style.h"
#include <Arduino.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <PNGdec.h>
#include <new>
#include <string.h>
#include <stdarg.h>

// Zion's settings, the same functions Settings on the knob calls (main.cpp).
extern int         host_get_brightness();
extern void        host_set_brightness(int v, bool save);
extern uint32_t    host_get_idle_ms();
extern void        host_set_idle_ms(uint32_t ms);
extern int         host_get_volume();
extern void        host_set_volume(int v, bool save);
extern int         host_tick_volume();
extern void        host_set_tick_volume(int v, bool save);
extern int         host_chime_volume();
extern void        host_set_chime_volume(int v, bool save);
extern bool        host_sound_chime();
extern void        host_sound_set_chime(bool on);
extern int         host_chime_count();
extern const char *host_chime_name(int i);
extern int         host_chime_index();
extern void        host_chime_set(int i);
extern void        host_chime_preview(int i);
// This fork, 2026-12-07: the hour gong, quiet hours, and the Ticking and Winding switches.
extern bool        host_gong_on();
extern void        host_set_gong_on(bool on);
extern bool        host_quiet_on();
extern int         host_quiet_from();
extern int         host_quiet_to();
extern void        host_set_quiet(bool on, int from, int to);
extern bool        host_tick_on();
extern void        host_set_tick_on(bool on);
extern bool        host_wind_on();
extern void        host_set_wind_on(bool on);
extern int         host_wind_days();
extern void        host_set_wind_days(int days);
extern void        host_wind_now();
extern int         host_wx_units_mode();
extern void        host_wx_units_set(int mode);
extern bool        host_location_name(char *out, size_t n);
extern int         host_geocode(const char *query, char names[][40], double *lats, double *lons, int maxN);
extern void        host_flight_get(phone_page::Flight &f);
extern float       host_get_range_km();
extern void        host_set_range_km(float km);
extern void        host_set_location_from_studio(const char *name, double lat, double lon,
                                                 long tzOffsetSec, bool haveTz);

namespace {

WebServer *s_web = nullptr;

// ---- a small JSON writer into one PSRAM buffer ------------------------------------------------
// Internal RAM is what this device runs short of, so nothing here is an Arduino String.
constexpr size_t JSON_CAP = 16384;   // room for ~30 looks, their chimes and the alarm sounds
char  *s_json = nullptr;
size_t s_len = 0;

bool json_begin() {
    if (!s_json) s_json = (char *)heap_caps_malloc(JSON_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_len = 0;
    if (s_json) s_json[0] = 0;
    return s_json != nullptr;
}
void jf(const char *fmt, ...) {
    if (!s_json || s_len >= JSON_CAP - 1) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(s_json + s_len, JSON_CAP - s_len, fmt, ap);
    va_end(ap);
    if (n > 0) s_len += ((size_t)n < JSON_CAP - s_len) ? (size_t)n : JSON_CAP - 1 - s_len;
}
void jstr(const char *s) {        // a quoted, escaped JSON string
    jf("\"");
    for (const unsigned char *p = (const unsigned char *)(s ? s : ""); *p; ++p) {
        if (*p == '"' || *p == '\\') jf("\\%c", *p);
        else if (*p < 0x20)          jf("\\u%04x", *p);
        else                         jf("%c", *p);
    }
    jf("\"");
}
// The page may reach the Orb by its address as well as by theorb.local (see restart() in
// index.html), which the browser treats as another site: this lets it read the answers.
void cors() { s_web->sendHeader("Access-Control-Allow-Origin", "*"); }

// One line per phone request, so a stuck phone can be diagnosed from the serial log.
void log_req() {
    net_presence::noteClient((uint32_t)s_web->client().remoteIP());   // remembered for hellos after a restart
    Serial.printf("[phone] %s %s %s\n", s_web->client().remoteIP().toString().c_str(),
                  s_web->method() == HTTP_GET ? "GET" : "POST", s_web->uri().c_str());
}

void json_send() {
    cors();
    s_web->sendHeader("Cache-Control", "no-store");
    s_web->setContentLength(s_len);
    s_web->send(200, "application/json", "");
    s_web->sendContent(s_json, s_len);
}
void send_ok() { cors(); s_web->send(200, "application/json", "{\"ok\":true}"); }
void send_err(int code, const char *why) { s_web->send(code, "text/plain", why); }

int  arg_int(const char *k, int def) { return s_web->hasArg(k) ? (int)s_web->arg(k).toInt() : def; }

// ---- screens -------------------------------------------------------------------------------------
//
// What each menu slot is, as a word the page can pick an icon for. Keyed by app_shell's Slot
// names rather than by number, so the Slot enum stays the one place the order is written.
const char *kind_of(int i) {
    switch (i) {
        case app_shell::APP_CLOCK:        return "clock";
        case app_shell::APP_FLIGHT:       return "flight";
#if !APPS_LAUNCH_ONE
        case app_shell::APP_WEATHER:      return "weather";
        case app_shell::APP_SURVEILLANCE: return "camera";
        case app_shell::APP_TICKER:       return "ticker";
#endif
        case app_shell::APP_INTEL:        return "news";
        case app_shell::APP_FORECAST:     return "weather";
        case app_shell::APP_ALARM:        return "alarm";
        case app_shell::APP_TIMER:        return "timer";
        case app_shell::APP_PHONE:        return "phone";
        case app_shell::APP_SETTINGS:     return "settings";
        default:                          return "other";
    }
}
// Screens worth waking up on. Not Alarm, Timer, Phone or Settings: those are places you visit.
bool can_start_on(const char *kind) {
    return strcmp(kind, "alarm") && strcmp(kind, "timer") && strcmp(kind, "phone") && strcmp(kind, "settings") && strcmp(kind, "other");
}
// Screens the phone can switch to. Settings is left to the knob: it takes the knob over.
bool can_show(int i) {
    return i >= 0 && i < app_shell::count() && !app_shell::hiddenAt(i) && strcmp(kind_of(i), "settings");
}

// The start screen is kept as its KIND ("flight"), never as a number: the numbers move
// whenever a screen is added to the menu, and a stored number would quietly start meaning
// another screen.
constexpr const char *PREF_NS = "orbphone";
void start_kind(char *out, size_t n) {
    Preferences p;
    out[0] = 0;
    if (p.begin(PREF_NS, true)) { p.getString("start", out, n); p.end(); }
    if (!out[0]) snprintf(out, n, "clock");
}

// Which screens are in the knob's menu. A theme lists the screens it wants (theme.json "apps"),
// and the phone can turn any of them on or off on top of that, kept here as "on_<kind>":
// absent means "as the theme says". Settings always stays: it is how the Orb gets fixed. The
// Phone screen is never in the menu: Settings > Phone app opens it (phone_qr.h).
bool can_toggle(const char *kind) {
    return strcmp(kind, "settings") && strcmp(kind, "phone") && strcmp(kind, "other");
}
void pref_key(char *out, size_t n, const char *kind) { snprintf(out, n, "on_%s", kind); }
int screen_choice(const char *kind) {      // -1 the theme's choice, 0 off, 1 on
    char key[16]; pref_key(key, sizeof(key), kind);
    Preferences p;
    int v = -1;
    if (p.begin(PREF_NS, true)) { v = p.getChar(key, -1); p.end(); }
    return v;
}
void apply_screen_choices() {
    static bool done = false;   // once: the boot start screen and the web server both ask
    if (done) return;
    done = true;
    for (int i = 0; i < app_shell::count(); ++i) {
        const char *k = kind_of(i);
        if (!can_toggle(k)) continue;
        const int c = screen_choice(k);
        if (c >= 0) app_shell::setHidden(i, c == 0);
    }
}

void screens_json() {
    char start[16];
    start_kind(start, sizeof(start));
    jf(",\"screen\":%d,\"start\":", app_shell::index()); jstr(start);
    jf(",\"screens\":[");
    bool first = true;
    for (int i = 0; i < app_shell::count(); ++i) {
        const char *k = kind_of(i);
        if (!can_toggle(k)) continue;
        jf("%s{\"i\":%d,\"kind\":", first ? "" : ",", i); jstr(k);
        jf(",\"name\":"); jstr(app_shell::nameAt(i));
        jf(",\"on\":%s,\"show\":%s,\"boot\":%s}", app_shell::hiddenAt(i) ? "false" : "true",
           can_show(i) ? "true" : "false", can_start_on(k) ? "true" : "false");
        first = false;
    }
    jf("]");
}

void handle_screen() {
    log_req();
    const int i = arg_int("i", -1);
    if (!can_show(i)) { send_err(400, "not a screen the phone can show"); return; }
    display::noteActivity();          // wake a dimmed screen: somebody wants to see this
    app_shell::selectApp(i);
    send_ok();
}

// ---- the state the page draws -----------------------------------------------------------------

// Settings > Display's dim choices, worded for a phone.
const uint32_t IDLE_MS[]  = { 0, 28800000UL, 14400000UL, 7200000UL, 3600000UL, 1800000UL, 600000UL, 120000UL };
const char *IDLE_LABEL[]  = { "Never", "After 8 hours", "After 4 hours", "After 2 hours", "After 1 hour",
                              "After 30 min", "After 10 min", "After 2 min" };

// The alarm's sound as the phone names it: "bell", or the look whose chime it is. "The worn
// look's chime" (what the knob picks) is named as that look.
const char *alarm_sound_id(const orb_alarm::Settings &a) {
    const char *slug = orb_alarm::soundSlug(a);
    if (!slug) return "bell";
    if (!*slug) return theme_select::activeSlug();
    return slug;
}
// A look's chime that the phone may choose: one chime_library found in its look's manifest.
bool is_alarm_chime(const char *slug) {
    if (!slug || !*slug) return false;
    for (int i = 0; i < chime_library::count(); ++i)
        if (!strcmp(chime_library::slug(i), slug)) return true;
    return false;
}

// st "idle", "running", "paused" or "ringing"; len the length it starts from, left what is left.
void timer_json() {
    jf("{\"st\":\"%s\",\"len\":%d,\"left\":%d}", orb_timer::stateName(), orb_timer::length(), orb_timer::secondsLeft());
}

void alarm_json() {
    const orb_alarm::Settings &a = orb_alarm::settings();
    jf("{\"on\":%s,\"h\":%d,\"m\":%d,\"rep\":%d,\"days\":%d,\"snd\":",
       a.on ? "true" : "false", a.hour, a.minute, (int)a.repeat, (int)a.days);
    jstr(alarm_sound_id(a));
    jf(",\"snoozed\":%s}", orb_alarm::snoozed(nullptr) ? "true" : "false");
}

// The bell, then every look's chime.
void alarm_sounds_json() {
    jf(",\"alarmSounds\":[{\"id\":\"bell\",\"name\":\"Bell\"}");
    for (int i = 0; i < chime_library::count(); ++i) {
        const char *slug = chime_library::slug(i);
        if (!*slug) continue;                       // a built-in hourly chime, not an alarm sound
        char name[56];
        snprintf(name, sizeof(name), "%s chime", chime_library::name(i));
        jf(",{\"id\":"); jstr(slug); jf(",\"name\":"); jstr(name); jf("}");
    }
    jf("]");
}

void handle_state() {
    log_req();
    if (!json_begin()) { send_err(503, "no memory"); return; }
    // "up" lets the page tell a restart that has not finished from a request that never
    // arrived: an Orb that has been up longer than the wait has not restarted at all.
    jf("{\"up\":%lu,\"page\":", (unsigned long)(millis() / 1000)); jstr(PHONE_PAGE_VERSION);
    jf(",\"fw\":"); jstr(FW_VERSION);
    jf(",\"wifi\":"); jstr(WiFi.SSID().c_str());
    jf(",\"ip\":"); jstr(WiFi.localIP().toString().c_str());
    // Which Orb this is, for the phone app to recognise it when it has to search the network
    // for an Orb whose address changed. The WiFi hardware address never changes.
    jf(",\"id\":"); jstr(WiFi.macAddress().c_str());
    // Which access point (which unit of a mesh) the Orb is on, and how well: for diagnosing
    // the time it takes a home network to find the Orb after a power cut.
    jf(",\"ap\":"); jstr(WiFi.BSSIDstr().c_str());
    jf(",\"ch\":%d,\"rssi\":%d", WiFi.channel(), (int)WiFi.RSSI());
    jf(",\"theme\":"); jstr(theme_select::activeSlug());

    // The looks on the card, remembered for THEMES_KEEP_MS. Listing them reads the card's
    // folder, a marker file per look and each look's theme.json, a dozen card reads and JSON
    // parses on the loop that draws the screen; asked for every second or two (the app while
    // it waits through a restart, a test harness), the second hand visibly stuttered
    // (2026-12-01). The list changes only when a look is installed or removed, and a look
    // change restarts the Orb, which empties this anyway.
    constexpr uint32_t THEMES_KEEP_MS = 30000;
    constexpr size_t   THEMES_CAP = 8192;
    static char    *themesJson = nullptr;
    static size_t   themesLen = 0;
    static uint32_t themesAt = 0;
    static bool     themesOk = false;   // a copy is kept and still fresh
    if (!themesOk || millis() - themesAt > THEMES_KEEP_MS) {
        static char slugs[theme_select::MAX_THEMES][theme_select::MAX_SLUG_LEN];
        const int n = theme_select::listInstalled(slugs);
        const size_t mark = s_len;
        jf(",\"themes\":[");
        for (int i = 0; i < n; ++i) {
            char label[64];
            theme_style::labelFor(slugs[i], label, sizeof(label));
            jf("%s{\"slug\":", i ? "," : ""); jstr(slugs[i]);
            jf(",\"name\":"); jstr(label); jf("}");
        }
        jf("]");
        themesLen = s_len - mark;
        if (!themesJson) themesJson = (char *)heap_caps_malloc(THEMES_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        themesOk = themesJson && themesLen < THEMES_CAP;   // otherwise: not kept, listed afresh next time
        if (themesOk) { memcpy(themesJson, s_json + mark, themesLen); themesAt = millis(); }
    } else {
        if (s_len + themesLen < JSON_CAP) { memcpy(s_json + s_len, themesJson, themesLen); s_len += themesLen; s_json[s_len] = 0; }
    }
    jf(",\"alarm\":"); alarm_json();
    alarm_sounds_json();
    jf(",\"timer\":"); timer_json();

    jf(",\"bright\":%d,\"idle\":%u,\"idleChoices\":[", host_get_brightness(), (unsigned)host_get_idle_ms());
    for (size_t i = 0; i < sizeof(IDLE_MS) / sizeof(IDLE_MS[0]); ++i) {
        jf("%s[%u,", i ? "," : "", (unsigned)IDLE_MS[i]); jstr(IDLE_LABEL[i]); jf("]");
    }
    jf("],\"vol\":%d,\"tick\":%d,\"chimeVol\":%d,\"chimeOn\":%s,\"chime\":%d,\"chimes\":[",
       host_get_volume(), host_tick_volume(), host_chime_volume(),
       host_sound_chime() ? "true" : "false", host_chime_index());
    const int nc = host_chime_count();
    for (int i = 0; i < nc; ++i) { if (i) jf(","); jstr(host_chime_name(i)); }
    jf("],\"gong\":%s,\"quietOn\":%s,\"quietFrom\":%d,\"quietTo\":%d,\"tickOn\":%s,\"windOn\":%s,\"windDays\":%d",
       host_gong_on() ? "true" : "false", host_quiet_on() ? "true" : "false", host_quiet_from(), host_quiet_to(),
       host_tick_on() ? "true" : "false", host_wind_on() ? "true" : "false", host_wind_days());
    char place[96] = "";
    host_location_name(place, sizeof(place));
    jf(",\"place\":"); jstr(place);
    jf(",\"wx\":%d", host_wx_units_mode());
    screens_json();
    phone_page::Flight f;
    host_flight_get(f);
    jf(",\"flight\":{\"units\":%d,\"rangeKm\":%.1f,\"alert\":%d,\"minAlt\":%d,\"mil\":%s,\"airports\":%s,"
       "\"ground\":%s,\"sweep\":%s,\"trail\":%d,\"maxAc\":%d,\"maxAcLimit\":%d}",
       f.units, f.rangeKm, f.alertMode, f.minAltFt, f.milOnly ? "true" : "false", f.airports ? "true" : "false",
       f.hideGround ? "true" : "false", f.sweep ? "true" : "false", f.trail, f.maxAc, f.maxAcLimit);
    jf("}");
    json_send();
}

// ---- changes ----------------------------------------------------------------------------------

// Sliders send a value as they move (live, not saved) and once more with save=1 on release.
void handle_set() {
    log_req();
    const bool save = s_web->hasArg("save");
    if (s_web->hasArg("bright"))   host_set_brightness(constrain(arg_int("bright", 128), 8, 255), save);
    if (s_web->hasArg("vol"))      host_set_volume(constrain(arg_int("vol", 50), 0, 100), save);
    if (s_web->hasArg("tick"))     host_set_tick_volume(constrain(arg_int("tick", 0), 0, 100), save);
    if (s_web->hasArg("chimeVol")) host_set_chime_volume(constrain(arg_int("chimeVol", 50), 0, 100), save);
    if (s_web->hasArg("idle"))     host_set_idle_ms((uint32_t)s_web->arg("idle").toInt());
    if (s_web->hasArg("chimeOn"))  host_sound_set_chime(arg_int("chimeOn", 1) != 0);
    if (s_web->hasArg("chime")) {
        const int i = arg_int("chime", -1);
        if (i >= 0 && i < host_chime_count()) host_chime_set(i);
    }
    // This fork, 2026-12-07.
    if (s_web->hasArg("gong"))     host_set_gong_on(arg_int("gong", 1) != 0);
    if (s_web->hasArg("quietOn") || s_web->hasArg("quietFrom") || s_web->hasArg("quietTo")) {
        const bool on = s_web->hasArg("quietOn") ? arg_int("quietOn", 1) != 0 : host_quiet_on();
        const int from = s_web->hasArg("quietFrom") ? constrain(arg_int("quietFrom", 22), 0, 23) : -1;
        const int to   = s_web->hasArg("quietTo")   ? constrain(arg_int("quietTo", 7), 0, 23)    : -1;
        host_set_quiet(on, from, to);
    }
    if (s_web->hasArg("tickOn"))   host_set_tick_on(arg_int("tickOn", 0) != 0);
    if (s_web->hasArg("windDays")) host_set_wind_days(arg_int("windDays", 1));
    if (s_web->hasArg("windOn"))   host_set_wind_on(arg_int("windOn", 0) != 0);
    if (s_web->hasArg("windNow"))  host_wind_now();
    if (s_web->hasArg("wx"))       host_wx_units_set(constrain(arg_int("wx", 0), 0, 2));
    if (s_web->hasArg("rangeKm")) {
        const float km = s_web->arg("rangeKm").toFloat();
        if (km >= 5 && km <= 500) host_set_range_km(km);
    }
    if (s_web->hasArg("screen")) {   // screen=<kind>&on=1|0: in the knob's menu or not
        const String k = s_web->arg("screen");
        if (!can_toggle(k.c_str())) { send_err(400, "that screen stays"); return; }
        const bool on = arg_int("on", 1) != 0;
        char key[16]; pref_key(key, sizeof(key), k.c_str());
        Preferences p;
        if (p.begin(PREF_NS, false)) { p.putChar(key, on ? 1 : 0); p.end(); }
        for (int i = 0; i < app_shell::count(); ++i)
            if (!strcmp(kind_of(i), k.c_str())) app_shell::setHidden(i, !on);
    }
    if (s_web->hasArg("start")) {
        const String k = s_web->arg("start");
        if (!can_start_on(k.c_str())) { send_err(400, "not a screen to start on"); return; }
        Preferences p;
        if (p.begin(PREF_NS, false)) { p.putString("start", k.c_str()); p.end(); }
    }
    send_ok();
}

// rep is orb_alarm::Repeat's number (0 every day, 1 weekdays, 2 just once, 3 picked days),
// days its bits (bit 0 Sunday), snd "bell" or a look whose chime it is.
void handle_alarm() {
    log_req();
    orb_alarm::Settings a = orb_alarm::settings();
    if (s_web->hasArg("on"))   a.on = arg_int("on", 0) != 0;
    if (s_web->hasArg("h"))    a.hour = arg_int("h", a.hour);
    if (s_web->hasArg("m"))    a.minute = arg_int("m", a.minute);
    if (s_web->hasArg("rep"))  a.repeat = (orb_alarm::Repeat)constrain(arg_int("rep", 0), 0, 3);
    if (s_web->hasArg("days")) a.days = (unsigned char)(arg_int("days", 0) & 0x7F);
    if (s_web->hasArg("snd")) {
        const String v = s_web->arg("snd");
        if (v == "bell" || v == "0") { a.sound = orb_alarm::SOUND_BELL; a.chime[0] = 0; }
        else if (v == "1")           { a.sound = orb_alarm::SOUND_THEME_CHIME; a.chime[0] = 0; }   // an older page
        else if (is_alarm_chime(v.c_str())) {
            a.sound = orb_alarm::SOUND_THEME_CHIME;
            snprintf(a.chime, sizeof(a.chime), "%s", v.c_str());
        } else { send_err(400, "no such sound"); return; }
    }
    orb_alarm::set(a);   // clamps, saves, and takes effect at once
    if (!json_begin()) { send_ok(); return; }
    jf("{\"ok\":true,\"alarm\":"); alarm_json(); jf("}");
    json_send();
}

// The app's own diary of a reconnect (each failed knock: when, how long, what went wrong),
// handed over once it is back, so a slow reconnect on a phone can be read in the serial log.
void handle_client_log() {
    String body = s_web->arg("plain");
    if (body.length() > 1500) body = body.substring(0, 1500);
    Serial.printf("[phone] %s app diary: %s\n", s_web->client().remoteIP().toString().c_str(), body.c_str());
    send_ok();
}

// do=start (secs= the length, optional), pause, resume, cancel or stop (a ringing timer).
// Answers with the timer as /api/state has it.
void handle_timer() {
    log_req();
    const String d = s_web->arg("do");
    if (d == "start")                      orb_timer::start(arg_int("secs", 0));
    else if (d == "pause")                 orb_timer::pause();
    else if (d == "resume")                orb_timer::resume();
    else if (d == "cancel" || d == "stop") orb_timer::cancel();
    else { send_err(400, "start, pause, resume, cancel or stop"); return; }
    if (!json_begin()) { send_ok(); return; }
    jf("{\"ok\":true,\"timer\":"); timer_json(); jf("}");
    json_send();
}

void handle_alarm_test() { log_req(); send_ok(); orb_alarm::ringNow(); }

// One ring of an alarm sound, from the Alarm tab's play buttons: snd as for /api/alarm.
void handle_alarm_sound() {
    log_req();
    const String v = s_web->arg("snd");
    if (v != "bell" && !is_alarm_chime(v.c_str())) { send_err(400, "no such sound"); return; }
    send_ok();
    alarm_sound::preview(v == "bell" ? nullptr : v.c_str());
}

void handle_chime_preview() {
    log_req();
    const int i = arg_int("i", -1);
    if (i < 0 || i >= host_chime_count()) { send_err(400, "no such chime"); return; }
    send_ok();
    Serial.printf("[phone] chime preview %d \"%s\"\n", i, host_chime_name(i));
    host_chime_preview(i);
}

// A town search. Blocks the loop for the lookup (about a second), as the knob's search does.
void handle_places() {
    const String q = s_web->arg("q");
    static char   names[5][40];
    static double lats[5], lons[5];
    const int n = host_geocode(q.c_str(), names, lats, lons, 5);
    if (!json_begin()) { send_err(503, "no memory"); return; }
    jf("[");
    for (int i = 0; i < n; ++i) {
        jf("%s{\"name\":", i ? "," : ""); jstr(names[i]);
        jf(",\"lat\":%.5f,\"lon\":%.5f}", lats[i], lons[i]);
    }
    jf("]");
    json_send();
}

// Applied live, no restart: the same path Orb Studio uses. The time zone is left as it is.
void handle_place() {
    if (!s_web->hasArg("lat") || !s_web->hasArg("lon")) { send_err(400, "missing lat/lon"); return; }
    const double lat = s_web->arg("lat").toDouble(), lon = s_web->arg("lon").toDouble();
    if (lat < -90 || lat > 90 || lon < -180 || lon > 180) { send_err(400, "bad position"); return; }
    char name[64];
    snprintf(name, sizeof(name), "%s", s_web->arg("name").c_str());
    host_set_location_from_studio(name, lat, lon, 0, false);
    send_ok();
}

// ---- pictures ---------------------------------------------------------------------------------
//
// Each theme's clock face, as a thumbnail for the phone. Sending the full PNG straight off the
// card froze the clock for seven seconds per theme, because the web server runs on the loop
// that draws the screen. So the Orb shrinks the face to THUMB_PX square first and sends that as
// an uncompressed 16-bit BMP: 80 KB, about a second. The phone keeps what it gets, so each
// phone asks once per theme. ?full=1 sends the original PNG instead, which the page falls back
// to if a phone cannot show the BMP.
//
// Memory is the constraint, not speed. With a rich theme worn, PSRAM can be down to a few
// hundred KB with no piece bigger than ~600 KB, so nothing here holds a whole picture: the PNG
// is read off the card a piece at a time, and shrunk one row at a time. About 140 KB in all.
constexpr int    THUMB_PX = 200;
constexpr size_t SEND_CHUNK = 8192;
constexpr uint32_t BMP_HDR = 14 + 40 + 12, BMP_ROW = THUMB_PX * 2, BMP_IMG = BMP_ROW * THUMB_PX;

void *ps_alloc(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); }

// PNGdec reads the file through these, one piece at a time, under the card lock.
void *png_open(const char *path, int32_t *size) {
    theme_sd::lock();
    File *f = new File(SD.open(path, FILE_READ));
    theme_sd::unlock();
    if (!*f) { delete f; return nullptr; }
    *size = (int32_t)f->size();
    return f;
}
void png_close(void *h) {
    if (!h) return;
    File *f = (File *)h;
    theme_sd::lock(); f->close(); theme_sd::unlock();
    delete f;
}
int32_t png_read(PNGFILE *pf, uint8_t *buf, int32_t len) {
    File *f = (File *)pf->fHandle;
    theme_sd::lock();
    const int32_t got = f->read(buf, len);
    theme_sd::unlock();
    if (got > 0) pf->iPos += got;
    return got;
}
int32_t png_seek(PNGFILE *pf, int32_t pos) {
    File *f = (File *)pf->fHandle;
    theme_sd::lock();
    const bool ok = f->seek(pos);
    theme_sd::unlock();
    if (ok) pf->iPos = pos;
    return ok ? pos : -1;
}

// One output row at a time: every source pixel adds into the thumbnail pixel it falls in, and
// a row is written out when the source moves past it.
struct Shrink {
    PNG      *png = nullptr;
    int       srcW = 0, srcH = 0, curRow = -1;
    uint16_t *line = nullptr;                // one decoded source row, RGB565
    uint32_t  acc[THUMB_PX * 4];             // r, g, b, count for the row being built
    uint8_t  *bmp = nullptr;                 // the finished BMP
};
Shrink *s_sh = nullptr;

void flush_row() {
    if (s_sh->curRow < 0) return;
    uint8_t *dst = s_sh->bmp + BMP_HDR + (size_t)(THUMB_PX - 1 - s_sh->curRow) * BMP_ROW;   // bottom-up
    const uint32_t *a = s_sh->acc;
    for (int x = 0; x < THUMB_PX; ++x, a += 4) {
        const uint32_t c = a[3] ? a[3] : 1;
        const uint16_t v = (uint16_t)(((a[0] / c) << 11) | ((a[1] / c) << 5) | (a[2] / c));
        dst[x * 2] = v & 0xFF; dst[x * 2 + 1] = v >> 8;
    }
    memset(s_sh->acc, 0, sizeof(s_sh->acc));
}

int shrink_line(PNGDRAW *d) {
    const int ty = d->y * THUMB_PX / s_sh->srcH;
    if (ty != s_sh->curRow) { flush_row(); s_sh->curRow = ty; }
    s_sh->png->getLineAsRGB565(d, s_sh->line, PNG_RGB565_LITTLE_ENDIAN, 0x00000000);
    for (int x = 0; x < d->iWidth; ++x) {
        const uint16_t v = s_sh->line[x];
        uint32_t *px = s_sh->acc + (size_t)(x * THUMB_PX / s_sh->srcW) * 4;
        px[0] += (v >> 11) & 0x1F; px[1] += (v >> 5) & 0x3F; px[2] += v & 0x1F; px[3] += 1;
    }
    return 1;
}

void bmp_header(uint8_t *b) {
    auto u16 = [&](size_t o, uint16_t v) { b[o] = v & 0xFF; b[o + 1] = v >> 8; };
    auto u32 = [&](size_t o, uint32_t v) { for (int i = 0; i < 4; ++i) b[o + i] = (v >> (8 * i)) & 0xFF; };
    memset(b, 0, BMP_HDR);
    b[0] = 'B'; b[1] = 'M'; u32(2, BMP_HDR + BMP_IMG); u32(10, BMP_HDR);
    u32(14, 40); u32(18, THUMB_PX); u32(22, THUMB_PX); u16(26, 1); u16(28, 16);
    u32(30, 3 /* BI_BITFIELDS */); u32(34, BMP_IMG); u32(38, 2835); u32(42, 2835);
    u32(54, 0xF800); u32(58, 0x07E0); u32(62, 0x001F);
}

// The thumbnail BMP, or nullptr (logged). Caller frees.
uint8_t *make_thumb(const char *path) {
    s_sh = (Shrink *)ps_alloc(sizeof(Shrink));
    void *pngMem = ps_alloc(sizeof(PNG));
    uint8_t *bmp = (uint8_t *)ps_alloc(BMP_HDR + BMP_IMG);
    bool ok = false;
    if (s_sh && pngMem && bmp) {
        memset(s_sh, 0, sizeof(Shrink));
        s_sh->curRow = -1;
        s_sh->bmp = bmp;
        s_sh->png = new (pngMem) PNG();
        const int rc = s_sh->png->open(path, png_open, png_close, png_read, png_seek, shrink_line);
        if (rc == PNG_SUCCESS) {
            s_sh->srcW = s_sh->png->getWidth();
            s_sh->srcH = s_sh->png->getHeight();
            s_sh->line = (uint16_t *)ps_alloc((size_t)s_sh->srcW * 2 + 16);
            if (s_sh->line && s_sh->srcW >= THUMB_PX && s_sh->srcH >= THUMB_PX) {
                const int rd = s_sh->png->decode(nullptr, 0);
                if (rd == PNG_SUCCESS) { flush_row(); bmp_header(bmp); ok = true; }
                else Serial.printf("[phone] thumb: decode failed %d\n", rd);
            }
            s_sh->png->close();
        } else {
            Serial.printf("[phone] thumb: open failed %d\n", rc);
        }
    } else {
        Serial.printf("[phone] thumb: no memory (largest free PSRAM block %u)\n",
                      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    }
    if (s_sh && s_sh->line) heap_caps_free(s_sh->line);
    if (pngMem) heap_caps_free(pngMem);
    if (s_sh) { heap_caps_free(s_sh); s_sh = nullptr; }
    if (!ok && bmp) { heap_caps_free(bmp); bmp = nullptr; }
    return bmp;
}

void send_head(const char *type, size_t len) {
    s_web->sendHeader("Cache-Control", "max-age=86400");
    s_web->setContentLength(len);
    s_web->send(200, type, "");
    // Without this, every send waits on the phone's delayed ACK: 9 KB a second instead of 46+.
    s_web->client().setNoDelay(true);
}

// The original file, a piece at a time.
bool send_file(const char *path, const char *type) {
    static uint8_t *buf = nullptr;
    if (!buf) buf = (uint8_t *)ps_alloc(SEND_CHUNK);
    if (!buf) return false;
    theme_sd::lock();
    File f = SD.open(path, FILE_READ);
    const size_t size = f ? f.size() : 0;
    theme_sd::unlock();
    if (!f) return false;
    send_head(type, size);
    for (size_t sent = 0; sent < size;) {
        theme_sd::lock();
        const int got = f.read(buf, SEND_CHUNK);
        theme_sd::unlock();
        if (got <= 0) break;
        s_web->sendContent((const char *)buf, (size_t)got);
        sent += (size_t)got;
    }
    theme_sd::lock(); f.close(); theme_sd::unlock();
    return true;
}

void handle_thumb() {
    const String slug = s_web->arg("slug");
    // Only a theme that is really on the card: the slug becomes part of a path.
    static char slugs[theme_select::MAX_THEMES][theme_select::MAX_SLUG_LEN];
    const int n = theme_select::listInstalled(slugs);
    bool found = false;
    for (int i = 0; i < n && !found; ++i) found = (slug == slugs[i]);
    if (!found) { send_err(404, "no such theme"); return; }

    const uint32_t t0 = millis();
    // thumb.png first (gift-v2, tools/match_look.py): the clock as worn, hands and all. The
    // bare plate is not the clock for The Watcher (its eye is a hand) or the Knight.
    static const char *const FACES[] = { "thumb.png", "clock_plate.png", "splash.png", "menu_plate.png", "settings_plate.png" };
    char path[96] = "";
    for (const char *face : FACES) {
        snprintf(path, sizeof(path), "/themes/%s/%s", slug.c_str(), face);
        theme_sd::lock();
        const bool there = SD.exists(path);
        theme_sd::unlock();
        if (there) break;
        path[0] = 0;
    }
    if (!path[0]) { send_err(404, "no picture"); return; }

    const bool full = s_web->hasArg("full");
    uint8_t *bmp = full ? nullptr : make_thumb(path);
    const bool shrunk = bmp != nullptr;
    if (shrunk) {
        send_head("image/bmp", BMP_HDR + BMP_IMG);
        for (size_t at = 0; at < BMP_HDR + BMP_IMG; at += SEND_CHUNK) {
            const size_t left = BMP_HDR + BMP_IMG - at;
            s_web->sendContent((const char *)bmp + at, left < SEND_CHUNK ? left : SEND_CHUNK);
        }
        heap_caps_free(bmp);
    } else if (!send_file(path, "image/png")) {   // could not shrink it: send it whole
        send_err(404, "no picture");
        return;
    }
    Serial.printf("[phone] %s %s in %u ms\n", shrunk ? "thumbnail of" : "full", path, (unsigned)(millis() - t0));
}

void handle_page() {
    log_req();
    phone_qr::phoneOpened();   // this fork: the "Scan to control" code has done its job
    s_web->sendHeader("Content-Encoding", "gzip");
    s_web->sendHeader("Cache-Control", "no-cache");
    s_web->send_P(200, "text/html", (PGM_P)PHONE_PAGE, PHONE_PAGE_LEN);
}

// This fork: the phone app says, once per load, whether it runs in Safari or from a Home
// Screen icon (app=0 or 1). The Orb's Phone screen shows the Home Screen guide from it.
void handle_homeguide() {
    log_req();
    phone_qr::phoneReport(arg_int("app", 0) == 1);
    send_ok();
}

void handle_icon() {
    s_web->sendHeader("Cache-Control", "max-age=604800");
    s_web->send_P(200, "image/png", (PGM_P)PHONE_ICON, PHONE_ICON_LEN);
}

}  // namespace

namespace phone_page {

void begin(WebServer &web) {
    s_web = &web;
    apply_screen_choices();   // every screen is registered by now (main.cpp adds them earlier in setup)
    web.on("/", HTTP_GET, handle_page);
    web.on("/api/state", HTTP_GET, handle_state);
    web.on("/api/set", HTTP_POST, handle_set);
    web.on("/api/alarm", HTTP_POST, handle_alarm);
    web.on("/api/timer", HTTP_POST, handle_timer);
    web.on("/api/clientlog", HTTP_POST, handle_client_log);
    web.on("/api/screen", HTTP_POST, handle_screen);
    web.on("/api/homeguide", HTTP_POST, handle_homeguide);
    web.on("/api/alarm-test", HTTP_POST, handle_alarm_test);
    web.on("/api/chime-preview", HTTP_POST, handle_chime_preview);
    web.on("/api/alarm-sound", HTTP_POST, handle_alarm_sound);
    web.on("/api/places", HTTP_POST, handle_places);
    web.on("/api/place", HTTP_POST, handle_place);
    web.on("/api/thumb", HTTP_GET, handle_thumb);
    web.on("/apple-touch-icon.png", HTTP_GET, handle_icon);
    web.on("/apple-touch-icon-precomposed.png", HTTP_GET, handle_icon);
    web.on("/favicon.ico", HTTP_GET, handle_icon);
}

int startScreen() {
    apply_screen_choices();   // runs before begin() at boot, and a turned-on screen can be the start
    char k[16];
    start_kind(k, sizeof(k));
    for (int i = 0; i < app_shell::count(); ++i)
        if (!app_shell::hiddenAt(i) && !strcmp(kind_of(i), k) && can_start_on(k)) return i;
    return -1;   // not on this Orb (the theme hides it, or this build leaves it out)
}

}  // namespace phone_page
#endif
