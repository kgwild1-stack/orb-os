#pragma once
// The Weather screen: today's weather, and a press away, the next three days. Part of this
// fork. Zion's Weather app (weather_view.*) is a rain radar, left out of launch builds; this
// is the forecast Kevin designed (planning canvas, board "WeatherOrb", 2026-12-02).
//
// Like the Alarm and Timer it brings no artwork of its own: it wears the Settings screen's
// themed background, glass, typefaces and colours, so it matches whatever look is on.
// The numbers come from the forecast main.cpp already fetches (weather.h); °F or °C and the
// town follow Settings, as the rest of the Orb does.
#include <lvgl.h>

namespace forecast_view {

// For app_shell::addLazy. No onTurn: turning the knob moves on to the next screen.
lv_obj_t *build();
void destroy();
void onEnter();
void onExit();
void onPress();          // now <-> the next three days

}  // namespace forecast_view
