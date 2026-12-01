#pragma once
// The Alarm app's screen, and the panel that covers any screen while the alarm rings.
// Part of this fork; see alarm.h.
//
// It brings no artwork or styling of its own. It wears the Settings screen's themed
// background, glass, typefaces and colours, so it matches whatever theme is on the Orb, and
// a theme needs nothing new to support it.
#include <lvgl.h>

namespace alarm_view {

// For app_shell::addLazy: built when first opened, given back when another screen needs the
// memory.
lv_obj_t *build();
void destroy();

void onEnter();
void onExit();
void onPress();
void onTurn(int delta);

// The ringing panel, over whatever screen is showing. Called by orb_alarm.
void showRinging();
void hideRinging();

}  // namespace alarm_view
