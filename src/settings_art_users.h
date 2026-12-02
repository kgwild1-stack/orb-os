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
#include "orb_timer.h"
#include "settings_sprite.h"
#include <lvgl.h>

inline bool settings_art_in_use() {
    const int cur = app_shell::index();
    return cur == app_shell::APP_SETTINGS || cur == app_shell::APP_ALARM || cur == app_shell::APP_TIMER ||
           cur == app_shell::APP_FORECAST || cur == app_shell::APP_PHONE || orb_alarm::ringing() ||
           orb_timer::ringing();
}

// The Settings screen's glass, for the OTHER screens that wear the Settings look: or nothing,
// when the look's glass is writing rather than glass.
//
// A look's Settings glass is usually a dome: highlights and a sheen spread over the whole
// dial, 12 to 79% of it across the 14 looks measured 2026-12-02. Aviator's instead carries
// its menu's title, the word SETTINGS, which covers 2% of the dial and then hangs over the
// Alarm, Timer, Weather and Phone screens, none of which is Settings. Nothing in a look says
// which it is, so it is measured: under 5% of the dial covered is a title, not glass, and
// those screens go without it. Counted once per decoded picture (about 200,000 pixels,
// a few milliseconds) and remembered.
inline const lv_img_dsc_t *settings_glass() {
    const lv_img_dsc_t *ov = settings_custom_overlay();
    if (!ov || !ov->data) return nullptr;
    static const uint8_t *s_for = nullptr;
    static bool s_isGlass = true;
    if (ov->data != s_for) {
        s_for = ov->data;
        const uint32_t px = (uint32_t)ov->header.w * ov->header.h;
        uint32_t seen = 0;
        if (ov->header.cf == LV_IMG_CF_TRUE_COLOR_ALPHA && ov->data_size >= px * 3) {
            for (uint32_t i = 0; i < px; ++i) if (ov->data[i * 3 + 2] > 8) ++seen;   // RGB565 then alpha
            s_isGlass = seen * 20u >= px;                                                // 5% or more
        } else {
            s_isGlass = true;   // a format this cannot read: show it, as before
        }
    }
    return s_isGlass ? ov : nullptr;
}
