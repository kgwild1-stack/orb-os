#pragma once
// The Timer app's screen, and the panel that covers any screen while the timer rings.
// Part of this fork; see orb_timer.h.
//
// Like the Alarm screen (alarm_view.h) it brings no artwork of its own: it wears the Settings
// screen's themed background, glass, typefaces and colours, so it matches whatever look is on.
#include <lvgl.h>

namespace timer_view {

// For app_shell::addLazy.
lv_obj_t *build();
void destroy();

void onEnter();
void onExit();
void onPress();
void onTurn(int delta);

// "Time's up", over whatever screen is showing. Called by orb_timer. It draws the theme's
// typefaces, colours and highlight on black, without the Settings background picture: that
// picture is shared with Settings, the Alarm and the Phone screen, and a panel that could
// outlive all of them must not hold it.
void showRinging();
void hideRinging();
bool ringingShown();

}  // namespace timer_view
