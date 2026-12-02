#pragma once
// The alarm clock. Part of this fork, not Zion's firmware: see OUR-NOTES.md.
//
// One alarm: just once, every day, weekdays, or days picked on the phone. It is set on the
// Orb's own Alarm screen (alarm_view.*) or in the phone app (phone_page.*), rings from any
// screen, starts soft and gets louder, and plays even when the Orb is muted. Press to stop,
// turn to snooze for nine minutes.
//
// Called from three places in Zion's code, one line each:
//   - the main loop (main.cpp, sim_main.cpp) calls tick();
//   - input_router::dispatch() hands the knob to input() while ringing() is true;
//   - the app menu registers the Alarm screen (alarm_view.h).
//
// Named orb_alarm rather than alarm, because alarm() is already a POSIX function.

#include <time.h>

namespace orb_alarm {

// These numbers are saved on the Orb and sent to the phone: add new ones at the end, never
// renumber.
enum Repeat { REPEAT_EVERY_DAY = 0, REPEAT_WEEKDAYS = 1, REPEAT_ONCE = 2, REPEAT_DAYS = 3 };
enum Sound  { SOUND_BELL = 0, SOUND_THEME_CHIME = 1 };

constexpr int CHIME_SLUG_LEN = 32;          // theme_select::MAX_SLUG_LEN

struct Settings {
    bool   on     = false;
    int    hour   = 7;     // 0..23
    int    minute = 0;     // 0..59
    Repeat repeat = REPEAT_EVERY_DAY;
    // REPEAT_DAYS: which days, bit 0 Sunday .. bit 6 Saturday (struct tm's tm_wday).
    unsigned char days = 0x3E;
    Sound  sound  = SOUND_BELL;
    // SOUND_THEME_CHIME: which theme's chime, by its folder name, so installing or removing
    // another look never changes it. "" means the chime of whatever look is worn, which is
    // what the knob's Sound row picks.
    char   chime[CHIME_SLUG_LEN] = "";
};

// "Every day", "Weekdays", "Just once", "Mon, Wed, Fri": for the Alarm screen.
void repeatLabel(const Settings &s, char *out, int n);

constexpr int SNOOZE_MINUTES      = 9;
constexpr int GIVE_UP_AFTER_MIN   = 10;   // stop by itself if nobody answers

const Settings &settings();
void set(const Settings &s);              // takes effect at once and is saved
// The alarm's sound for these settings: nullptr for the bell, else a theme's slug ("" = the
// worn look's), for alarm_sound::start().
const char *soundSlug(const Settings &s);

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
