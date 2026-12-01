// The alarm clock: what is set, when it rings, snooze, and saving it. See alarm.h.
#include "alarm.h"
#include "alarm_sound.h"
#include "alarm_view.h"
#include "orb_time.h"
#include <lvgl.h>        // lv_tick_get: a millisecond clock on both the device and the simulator
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <Preferences.h>
#define ALOG(...) Serial.printf(__VA_ARGS__)
#else
#define ALOG(...) printf(__VA_ARGS__)
#endif
#if defined(ESP_PLATFORM)
#include "display.h"     // display::noteActivity: wake a dimmed screen
#endif

namespace {

orb_alarm::Settings s_set;
bool     s_loaded      = false;
bool     s_ringing     = false;
uint32_t s_ringStartMs = 0;
uint32_t s_lastWakeMs  = 0;
uint32_t s_lastCheckMs = 0;
time_t   s_snoozeUntil = 0;       // 0 = not snoozed
long long s_lastFiredKey = -1;     // which minute last rang, so one minute rings once
unsigned s_changes     = 0;

// ---- saving -------------------------------------------------------------------------------
// Its own namespace on the device, not Zion's "capsuleradar", so nothing here can collide
// with his keys or be wiped by a change to them.
#ifdef ARDUINO
constexpr const char *NVS_NS = "orbalarm";
#else
// The simulator keeps it beside its stand-in SD card. sim/ is ignored by Git.
constexpr const char *SIM_FILE = "sim/alarm.txt";
#endif

void clamp(orb_alarm::Settings &s) {
    if (s.hour < 0 || s.hour > 23)     s.hour = 7;
    if (s.minute < 0 || s.minute > 59) s.minute = 0;
    if (s.repeat != orb_alarm::REPEAT_WEEKDAYS) s.repeat = orb_alarm::REPEAT_EVERY_DAY;
    if (s.sound != orb_alarm::SOUND_THEME_CHIME) s.sound = orb_alarm::SOUND_BELL;
}

void load() {
    s_loaded = true;
#ifdef ARDUINO
    Preferences p;
    if (p.begin(NVS_NS, true)) {
        s_set.on     = p.getBool("on", false);
        s_set.hour   = p.getInt("h", 7);
        s_set.minute = p.getInt("m", 0);
        s_set.repeat = (orb_alarm::Repeat)p.getInt("rep", 0);
        s_set.sound  = (orb_alarm::Sound)p.getInt("snd", 0);
        p.end();
    }
#else
    if (FILE *f = fopen(SIM_FILE, "r")) {
        int on = 0, h = 7, m = 0, rep = 0, snd = 0;
        if (fscanf(f, "%d %d %d %d %d", &on, &h, &m, &rep, &snd) == 5) {
            s_set.on = on != 0; s_set.hour = h; s_set.minute = m;
            s_set.repeat = (orb_alarm::Repeat)rep; s_set.sound = (orb_alarm::Sound)snd;
        }
        fclose(f);
    }
#endif
    clamp(s_set);
    ALOG("[alarm] %s, %02d:%02d, %s, %s\n", s_set.on ? "on" : "off", s_set.hour, s_set.minute,
         s_set.repeat == orb_alarm::REPEAT_WEEKDAYS ? "weekdays" : "every day",
         s_set.sound == orb_alarm::SOUND_THEME_CHIME ? "theme chime" : "bell");
}

void save() {
#ifdef ARDUINO
    Preferences p;
    if (p.begin(NVS_NS, false)) {
        p.putBool("on", s_set.on);
        p.putInt("h", s_set.hour);
        p.putInt("m", s_set.minute);
        p.putInt("rep", (int)s_set.repeat);
        p.putInt("snd", (int)s_set.sound);
        p.end();
    }
#else
    if (FILE *f = fopen(SIM_FILE, "w")) {
        fprintf(f, "%d %d %d %d %d\n", s_set.on ? 1 : 0, s_set.hour, s_set.minute,
                (int)s_set.repeat, (int)s_set.sound);
        fclose(f);
    }
#endif
}

// ---- ringing ------------------------------------------------------------------------------

void wake_screen() {
#if defined(ESP_PLATFORM)
    display::noteActivity();
#endif
}

void start_ringing(const char *why) {
    if (s_ringing) return;
    s_ringing = true;
    s_ringStartMs = lv_tick_get();
    s_lastWakeMs = s_ringStartMs;
    const bool chime = s_set.sound == orb_alarm::SOUND_THEME_CHIME && alarm_sound::themeChimeAvailable();
    ALOG("[alarm] ringing (%s), %s\n", why, chime ? "theme chime" : "bell");
    wake_screen();
    alarm_sound::start(chime);
    alarm_view::showRinging();
    ++s_changes;
}

void stop_ringing() {
    if (!s_ringing) return;
    s_ringing = false;
    alarm_sound::stop();
    alarm_view::hideRinging();
    ++s_changes;
}

bool day_matches(const struct tm &ti) {
    if (s_set.repeat == orb_alarm::REPEAT_WEEKDAYS) return ti.tm_wday >= 1 && ti.tm_wday <= 5;
    return true;
}

#ifndef ARDUINO
// Simulator only: ORB_ALARM_TEST_IN=30 rings thirty seconds after launch, on whatever screen
// is showing, so the ringing can be tried without waiting for a real time.
void sim_test_ring(uint32_t nowMs) {
    static int  s_testInSec = -2;      // -2 = not read yet, -1 = not asked for or done
    static uint32_t s_startMs = 0;
    if (s_testInSec == -2) {
        const char *v = getenv("ORB_ALARM_TEST_IN");
        s_testInSec = v ? atoi(v) : -1;
        s_startMs = nowMs;
        if (s_testInSec >= 0) ALOG("[alarm] test: ringing in %d s\n", s_testInSec);
    }
    if (s_testInSec >= 0 && nowMs - s_startMs >= (uint32_t)s_testInSec * 1000u) {
        s_testInSec = -1;
        start_ringing("simulator test");
    }
}
#endif

}  // namespace

namespace orb_alarm {

const Settings &settings() {
    if (!s_loaded) load();
    return s_set;
}

void set(const Settings &s) {
    if (!s_loaded) load();
    s_set = s;
    clamp(s_set);
    // Turning it off, or moving it, is a fresh start: forget a snooze for the old setting,
    // and let the new minute ring even if it is the one that already rang today.
    s_snoozeUntil = 0;
    s_lastFiredKey = -1;
    save();
    ++s_changes;
}

void tick() {
    if (!s_loaded) load();
    const uint32_t now = lv_tick_get();

    if (s_ringing) {
        const uint32_t elapsed = now - s_ringStartMs;
        alarm_sound::update(elapsed);
        // Keep the screen awake for as long as it rings, so the panel can be read.
        if (now - s_lastWakeMs >= 5000) { s_lastWakeMs = now; wake_screen(); }
        if (elapsed >= (uint32_t)GIVE_UP_AFTER_MIN * 60u * 1000u) {
            ALOG("[alarm] nobody answered; stopped after %d minutes\n", GIVE_UP_AFTER_MIN);
            stop_ringing();
            s_snoozeUntil = 0;
        }
        return;
    }

#ifndef ARDUINO
    sim_test_ring(now);
    if (s_ringing) return;
#endif

    if (now - s_lastCheckMs < 250) return;
    s_lastCheckMs = now;

    struct tm ti;
    if (!orb_local_time(&ti)) return;          // clock not set yet: nothing can ring

    if (s_snoozeUntil && time(nullptr) >= s_snoozeUntil) {
        s_snoozeUntil = 0;
        start_ringing("snooze over");
        return;
    }

    if (s_set.on && ti.tm_hour == s_set.hour && ti.tm_min == s_set.minute && day_matches(ti)) {
        const long long key = ((long long)ti.tm_year * 400 + ti.tm_yday) * 1440 + ti.tm_hour * 60 + ti.tm_min;
        if (key != s_lastFiredKey) {
            s_lastFiredKey = key;
            s_snoozeUntil = 0;
            start_ringing("alarm time");
        }
    }
}

bool ringing() { return s_ringing; }

void input(int delta, bool pressed) {
    if (!s_ringing) return;
    if (pressed) {
        ALOG("[alarm] stopped\n");
        stop_ringing();
        s_snoozeUntil = 0;
    } else if (delta != 0) {
        stop_ringing();
        s_snoozeUntil = time(nullptr) + SNOOZE_MINUTES * 60;
        ALOG("[alarm] snoozed for %d minutes\n", SNOOZE_MINUTES);
    }
}

void ringNow() {
    s_snoozeUntil = 0;
    start_ringing("test");
}

bool snoozed(struct tm *until) {
    if (!s_snoozeUntil) return false;
    if (until) localtime_r(&s_snoozeUntil, until);
    return true;
}

bool clockSet() {
    struct tm ti;
    return orb_local_time(&ti);
}

unsigned changeCount() { return s_changes; }

}  // namespace orb_alarm
