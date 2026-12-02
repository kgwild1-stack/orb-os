// The kitchen timer: counting down, ringing, and saving its length. See orb_timer.h.
#include "orb_timer.h"
#include "alarm.h"          // ringing(): the alarm comes first
#include "alarm_sound.h"    // the same soft-to-loud ring as the alarm
#include "timer_view.h"     // the "Time's up" panel
#include <lvgl.h>           // lv_tick_get: a millisecond clock on both the device and the simulator
#include <stdio.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <Preferences.h>
#define TLOG(...) Serial.printf(__VA_ARGS__)
#else
#define TLOG(...) printf(__VA_ARGS__)
#endif
#if defined(ESP_PLATFORM)
#include "display.h"        // display::noteActivity: wake a dimmed screen
#endif

namespace {

orb_timer::State s_state  = orb_timer::IDLE;
int      s_length    = 10 * 60;   // seconds
bool     s_loaded    = false;
uint32_t s_endMs     = 0;         // lv_tick_get() when a running timer reaches zero
int      s_pausedLeftMs = 0;
uint32_t s_ringStartMs = 0, s_lastWakeMs = 0;
unsigned s_changes   = 0;

int clamp_len(int s) {
    return s < orb_timer::MIN_SECONDS ? orb_timer::MIN_SECONDS : s > orb_timer::MAX_SECONDS ? orb_timer::MAX_SECONDS : s;
}

// Its own namespace on the device, like the alarm's, so nothing here can touch Zion's keys.
void load() {
    s_loaded = true;
#ifdef ARDUINO
    Preferences p;
    if (p.begin("orbtimer", true)) { s_length = clamp_len(p.getInt("len", 10 * 60)); p.end(); }
#endif
}
void save() {
#ifdef ARDUINO
    Preferences p;
    if (p.begin("orbtimer", false)) { p.putInt("len", s_length); p.end(); }
#endif
}

void wake_screen() {
#if defined(ESP_PLATFORM)
    display::noteActivity();
#endif
}

void set_state(orb_timer::State s) { s_state = s; ++s_changes; }

void stop_ringing() {
    if (s_state != orb_timer::RINGING) return;
    // The sound is shared with the alarm: if the alarm has taken it over, it is the alarm's.
    if (!orb_alarm::ringing()) alarm_sound::stop();
    timer_view::hideRinging();
    set_state(orb_timer::IDLE);
}

}  // namespace

namespace orb_timer {

State state() { return s_state; }
const char *stateName() {
    static const char *const N[] = { "idle", "running", "paused", "ringing" };
    return N[s_state];
}

int length() { if (!s_loaded) load(); return s_length; }
void setLength(int seconds) {
    if (!s_loaded) load();
    s_length = clamp_len(seconds);
    save();
    ++s_changes;
}

void start(int seconds) {
    if (!s_loaded) load();
    if (s_state == RINGING) stop_ringing();
    if (seconds > 0) { s_length = clamp_len(seconds); save(); }
    s_endMs = lv_tick_get() + (uint32_t)s_length * 1000u;
    TLOG("[timer] started, %d s\n", s_length);
    set_state(RUNNING);
}

void pause() {
    if (s_state != RUNNING) return;
    const int left = (int)(s_endMs - lv_tick_get());
    s_pausedLeftMs = left > 0 ? left : 0;
    set_state(PAUSED);
}

void resume() {
    if (s_state != PAUSED) return;
    s_endMs = lv_tick_get() + (uint32_t)s_pausedLeftMs;
    set_state(RUNNING);
}

void cancel() {
    if (s_state == RINGING) { stop_ringing(); return; }
    if (s_state != IDLE) { TLOG("[timer] cancelled\n"); set_state(IDLE); }
}

int secondsLeft() {
    switch (s_state) {
        case RUNNING: { const int ms = (int)(s_endMs - lv_tick_get()); return ms > 0 ? (ms + 999) / 1000 : 0; }
        case PAUSED:  return (s_pausedLeftMs + 999) / 1000;
        case RINGING: return 0;
        default:      return length();
    }
}

void tick() {
    if (s_state == RUNNING && (int32_t)(lv_tick_get() - s_endMs) >= 0) {
        if (orb_alarm::ringing()) {             // the alarm has the speaker: just finish
            TLOG("[timer] done while the alarm rings\n");
            set_state(IDLE);
            return;
        }
        TLOG("[timer] time's up\n");
        s_ringStartMs = s_lastWakeMs = lv_tick_get();
        set_state(RINGING);
        wake_screen();
        alarm_sound::start(nullptr);            // the bell
        timer_view::showRinging();
        return;
    }
    if (s_state != RINGING) return;
    if (orb_alarm::ringing()) { stop_ringing(); return; }   // the alarm took over
    const uint32_t now = lv_tick_get(), elapsed = now - s_ringStartMs;
    alarm_sound::update(elapsed);
    if (now - s_lastWakeMs >= 5000) { s_lastWakeMs = now; wake_screen(); }
    if (elapsed >= (uint32_t)GIVE_UP_AFTER_MIN * 60u * 1000u) {
        TLOG("[timer] nobody answered; stopped after %d minutes\n", GIVE_UP_AFTER_MIN);
        stop_ringing();
    }
}

bool ringing() { return s_state == RINGING; }

void input(int delta, bool pressed) {
    if (s_state == RINGING && (pressed || delta != 0)) { TLOG("[timer] stopped\n"); stop_ringing(); }
}

unsigned changeCount() { return s_changes; }

}  // namespace orb_timer
