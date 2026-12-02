#pragma once
// The alarm's sound: a built-in bell, or the worn theme's chime, starting soft and rising to
// full volume over a minute, and playing even when the Orb is muted. Part of this fork; see
// alarm.h.
//
// On the Orb it goes through Zion's audio.h, using the "ignore mute" path his chime previews
// use, and puts his volume back when it stops. In the simulator there is no audio.cpp, so it
// plays through SDL instead: you hear it from the Mac's speakers.
#include <stdint.h>

namespace alarm_sound {

// Does the worn theme ship a chime the alarm could use?
bool themeChimeAvailable();
// Is this look's chime on the card? "" asks about the worn look.
bool chimeAvailable(const char *slug);

// `chimeSlug`: nullptr rings the bell; otherwise that look's chime ("" = the worn look's),
// or the bell if it is not there.
void start(const char *chimeSlug);
// Call while ringing with the time since it started; it handles the rise in volume and
// repeats the sound.
void update(uint32_t elapsedMs);
void stop();

// Play the sound once, at the Orb's volume and even when muted, so somebody choosing it can
// hear it (the phone app's play buttons). Same `chimeSlug` as start(). Not while ringing.
void preview(const char *chimeSlug);

// The volume the alarm is playing at, 0..100, for a given time since it started.
int levelAt(uint32_t elapsedMs);

}  // namespace alarm_sound
