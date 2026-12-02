#pragma once
// The kitchen timer. Part of this fork, not Zion's firmware: see OUR-NOTES.md.
//
// One countdown, set and started on the Orb's own Timer screen (timer_view.*) or in the phone
// app (phone_page.*). When it runs out it rings with the alarm's sound, starting soft and
// getting louder, even when the Orb is muted, until any press or turn stops it.
//
// Called from Zion's code in one line each, like the alarm:
//   - the main loop (main.cpp, sim_main.cpp) calls tick();
//   - input_router::dispatch() hands the knob to input() while ringing() is true;
//   - the app menu registers the Timer screen (app_shell::APP_TIMER).
//
// The alarm comes first: if it rings while the timer does, the timer gives way and stops.

namespace orb_timer {

enum State { IDLE = 0, RUNNING, PAUSED, RINGING };

constexpr int MIN_SECONDS      = 60;
constexpr int MAX_SECONDS      = 3 * 3600;
constexpr int GIVE_UP_AFTER_MIN = 5;      // stop ringing by itself if nobody answers

State state();
const char *stateName();                  // "idle", "running", "paused", "ringing"

// The length it starts from, kept between restarts. Clamped to MIN..MAX_SECONDS.
int  length();
void setLength(int seconds);

void start(int seconds = 0);              // 0: the saved length. Starting saves the length.
void pause();
void resume();
void cancel();                            // back to idle, the length kept

// Seconds left while running or paused; the length when idle; 0 while ringing.
int  secondsLeft();

void tick();                              // every pass of the main loop; cheap
bool ringing();
void input(int delta, bool pressed);      // the knob while ringing: anything stops it

// Bumps whenever the state changes, so a screen can redraw without comparing every field.
unsigned changeCount();

}  // namespace orb_timer
