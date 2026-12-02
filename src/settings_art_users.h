#pragma once
// Who is showing the Settings screen's themed background right now. Part of this fork.
//
// Settings, the Alarm, the Timer, the Weather screen and the Phone screen all wear the same
// decoded Settings picture (settings_sprite.h), and so does the alarm's ringing panel. It may
// only be handed back (settings_sprite_release) when none of them is on screen. This list
// was copied into each screen that wears the picture, and every new screen meant finding
// every copy; one missed would free the picture under a screen still showing it. One list.
#include "alarm.h"
#include "app_shell.h"

inline bool settings_art_in_use() {
    const int cur = app_shell::index();
    return cur == app_shell::APP_SETTINGS || cur == app_shell::APP_ALARM || cur == app_shell::APP_TIMER ||
           cur == app_shell::APP_FORECAST || cur == app_shell::APP_PHONE || orb_alarm::ringing();
}
