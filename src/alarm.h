#pragma once
// The alarm clock. Part of this fork, not Zion's firmware: see OUR-NOTES.md.
//
// One alarm, every day or weekdays only. It is set on the Orb's own Alarm screen
// (alarm_view.*), rings from any screen, starts soft and gets louder, and plays even when
// the Orb is muted. Press to stop, turn to snooze for nine minutes.
//
// Called from three places in Zion's code, one line each:
//   - the main loop (main.cpp, sim_main.cpp) calls tick();
//   - input_router::dispatch() hands the knob to input() while ringing() is true;
//   - the app menu registers the Alarm screen (alarm_view.h).
//
// Named orb_alarm rather than alarm, because alarm() is already a POSIX function.

#include <time.h>

namespace orb_alarm {

enum Repeat { REPEAT_EVERY_DAY = 0, REPEAT_WEEKDAYS = 1 };
enum Sound  { SOUND_BELL = 0, SOUND_THEME_CHIME = 1 };

struct Settings {
    bool   on     = false;
    int    hour   = 7;     // 0..23
    int    minute = 0;     // 0..59
    Repeat repeat = REPEAT_EVERY_DAY;
    Sound  sound  = SOUND_BELL;
};

constexpr int SNOOZE_MINUTES      = 9;
constexpr int GIVE_UP_AFTER_MIN   = 10;   // stop by itself if nobody answers

const Settings &settings();
void set(const Settings &s);              // takes effect at once and is saved

// Every pass of the main loop. Cheap: it only reads the clock a few times a second.
void tick();

bool ringing();
// The knob while ringing: a press stops it, a turn either way snoozes it.
void input(int delta, bool pressed);

// Ring now, as if the time had come. The Alarm screen's Test row.
void ringNow();

// Snoozed and waiting to ring again. `until` is filled with the local time it will ring.
bool snoozed(struct tm *until = nullptr);

// The Orb's clock has been set (over WiFi or from the RTC). Until it is, nothing can ring.
bool clockSet();

// Bumps whenever anything the Alarm screen shows changes on its own (ringing, snoozing,
// stopping), so the screen can redraw without polling every field.
unsigned changeCount();

}  // namespace orb_alarm
