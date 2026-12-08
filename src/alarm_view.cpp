// The Alarm screen and the ringing panel. See alarm_view.h.
//
// Laid out exactly like the Settings wheel, from the same theme numbers: the selected row
// sits at the wheel's centre, where a theme paints its highlight band into the Settings
// background, and the rows above and below lean and fade the way Settings' rows do. That is
// what makes it look like part of whichever theme is worn, rather than something placed on
// top of it.
#include "text_lift.h"   // this fork: words lifted off the dial by a drop shadow
#include "alarm_view.h"
#include "settings_art_users.h"   // settings_art_in_use(): one list of who wears the Settings art
#include "alarm.h"
#include "alarm_sound.h"
#include "app_shell.h"        // index() and the Slot names, to know whose art is on screen
#include "settings_sprite.h"  // the Settings screen's themed background and glass
#include "theme_font.h"       // the Settings screen's typefaces
#include "theme_style.h"      // the Settings screen's colours, highlight and wheel shape
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace {

// ---- the theme's look, borrowed from Settings ------------------------------------------------

lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

lv_obj_t *add_plate(lv_obj_t *parent) {
    const lv_img_dsc_t *plate = settings_custom_plate();
    if (!plate) return nullptr;
    lv_obj_t *img = lv_img_create(parent);
    lv_img_set_src(img, plate);
    lv_obj_center(img);
    lv_obj_move_background(img);
    return img;
}

lv_obj_t *add_glass(lv_obj_t *parent) {
    const lv_img_dsc_t *ov = settings_glass();
    if (!ov) return nullptr;
    lv_obj_t *img = lv_img_create(parent);
    lv_img_set_src(img, ov);
    lv_obj_center(img);
    lv_obj_move_foreground(img);
    return img;
}

lv_obj_t *add_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int opa) {
    lv_obj_t *l = lv_label_create(parent);
    text_lift::apply(l);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, hex(color), 0);
    lv_obj_set_style_text_opa(l, (lv_opa_t)opa, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}


void format_time(char *out, size_t n, int hour, int minute) {
    const int h12 = (hour % 12 == 0) ? 12 : hour % 12;
    snprintf(out, n, "%d:%02d %s", h12, minute, hour < 12 ? "AM" : "PM");
}

// ---- the Alarm screen ----------------------------------------------------------------------

// Back last, as Settings ends its list: this screen keeps the knob, and without a row to
// leave by only the rock got out, which nothing on screen says (Kevin stuck here, 2026-12-02).
enum Row { ROW_ON = 0, ROW_TIME, ROW_REPEAT, ROW_SOUND, ROW_TEST, ROW_BACK, ROW_COUNT };
enum Edit { EDIT_NONE = 0, EDIT_HOUR, EDIT_MINUTE };

lv_obj_t  *s_screen = nullptr;
lv_obj_t  *s_plate = nullptr, *s_glass = nullptr, *s_hl = nullptr;
lv_obj_t  *s_row[ROW_COUNT] = {};
lv_timer_t *s_timer = nullptr;
int        s_sel = 0;
Edit       s_edit = EDIT_NONE;
orb_alarm::Settings s_draft;    // the time being set, saved when it is finished
unsigned   s_seenChanges = ~0u;
bool       s_seenClock = false;
int        s_seenMinute = -1;

void row_text(int r, char *out, size_t n) {
    const orb_alarm::Settings &s = (s_edit != EDIT_NONE) ? s_draft : orb_alarm::settings();
    char t[16];
    switch (r) {
        case ROW_ON: {
            struct tm until;
            if (orb_alarm::snoozed(&until)) {
                format_time(t, sizeof(t), until.tm_hour, until.tm_min);
                snprintf(out, n, "Snoozed until %s", t);
            } else if (s.on && !orb_alarm::clockSet()) {
                snprintf(out, n, "Alarm: On, clock not set");
            } else {
                snprintf(out, n, "Alarm: %s", s.on ? "On" : "Off");
            }
            break;
        }
        case ROW_TIME: {
            // The part being set is marked <like this>. Plain ASCII, because a theme's face
            // carries no symbols beyond it and anything else draws as an empty box.
            const int h12 = (s.hour % 12 == 0) ? 12 : s.hour % 12;
            const char *ap = s.hour < 12 ? "AM" : "PM";
            if (s_edit == EDIT_HOUR)        snprintf(out, n, "Time: <%d>:%02d %s", h12, s.minute, ap);
            else if (s_edit == EDIT_MINUTE) snprintf(out, n, "Time: %d:<%02d> %s", h12, s.minute, ap);
            else { format_time(t, sizeof(t), s.hour, s.minute); snprintf(out, n, "Time: %s", t); }
            break;
        }
        case ROW_REPEAT: {
            char r[40];
            orb_alarm::repeatLabel(s, r, sizeof(r));
            snprintf(out, n, "Repeat: %s", r);
            break;
        }
        case ROW_SOUND: {
            // A chime picked on the phone may be another look's: "Chime" covers both.
            const char *slug = orb_alarm::soundSlug(s);
            const bool chime = slug && alarm_sound::chimeAvailable(slug);
            snprintf(out, n, "Sound: %s", chime ? (*slug ? "Chime" : "Theme chime") : "Bell");
            break;
        }
        case ROW_TEST: snprintf(out, n, "Test alarm"); break;
        default:       snprintf(out, n, "Back"); break;
    }
}

// The Settings wheel's geometry (settings_view.cpp, wheel_layout), from the same theme numbers.
void place_row(lv_obj_t *l, int d, bool sel, const theme_style::Settings &ss) {
    const float angleDeg = fabsf((float)d) * ss.wheelStepDeg;
    if (angleDeg >= 90.0f) { lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_clear_flag(l, LV_OBJ_FLAG_HIDDEN);
    const float a  = angleDeg * (float)M_PI / 180.0f;
    const float sy = ss.wheelCy + (d < 0 ? -1.0f : 1.0f) * ss.wheelR * sinf(a);
    const float sx = ss.wheelRx * (1.0f - cosf(a));
    // As wide as the round glass allows at this height, less a margin for the bezel.
    const float chord = 2.0f * sqrtf(fmaxf(0.0f, 233.0f * 233.0f - sy * sy));
    const float maxW  = fmaxf(80.0f, chord - 2.0f * fabsf(sx) - 52.0f);
    const lv_font_t *font = sel ? theme_font::settings_sel() : theme_font::settings_item();
    const float fall = fmaxf(0.0f, cosf(a));
    const int   fade = (int)lroundf(255.0f * powf(fall, 2.0f * ss.wheelFade));
    const int   opa  = fade * (sel ? ss.selOpa : ss.itemOpa) / 255;
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, hex(sel ? ss.selColor : ss.itemColor), 0);
    lv_obj_set_style_text_opa(l, (lv_opa_t)opa, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, (lv_coord_t)lroundf(maxW), lv_font_get_line_height(font));
    lv_obj_align(l, LV_ALIGN_CENTER, (lv_coord_t)lroundf(sx), (lv_coord_t)lroundf(sy));
}

void refresh() {
    if (!s_screen) return;
    const theme_style::Settings &ss = theme_style::settings();
    char buf[48];
    for (int r = 0; r < ROW_COUNT; ++r) {
        row_text(r, buf, sizeof(buf));
        lv_label_set_text(s_row[r], buf);
        place_row(s_row[r], r - s_sel, r == s_sel, ss);
    }
    if (s_hl) lv_obj_align(s_hl, LV_ALIGN_CENTER, 0, (lv_coord_t)lroundf(ss.wheelCy));
    s_seenChanges = orb_alarm::changeCount();
}

// What the rows say can change on its own: the clock gets set, a snooze runs out, the alarm
// rings and is stopped. Checked twice a second while the screen is built.
void watch(lv_timer_t *) {
    struct tm ti;
    const bool clock = orb_alarm::clockSet();
    time_t now = time(nullptr);
    localtime_r(&now, &ti);
    if (orb_alarm::changeCount() != s_seenChanges || clock != s_seenClock || ti.tm_min != s_seenMinute) {
        s_seenClock = clock;
        s_seenMinute = ti.tm_min;
        refresh();
    }
}

void attach_art() {
    if (!s_plate) s_plate = add_plate(s_screen);
    if (!s_glass) s_glass = add_glass(s_screen);
    if (s_glass) lv_obj_move_foreground(s_glass);
}

void release_art() {
    if (s_plate) { lv_obj_del(s_plate); s_plate = nullptr; }
    if (s_glass) { lv_obj_del(s_glass); s_glass = nullptr; }
}

// ---- the ringing panel ---------------------------------------------------------------------

lv_obj_t *s_ring = nullptr;

}  // namespace

namespace alarm_view {

lv_obj_t *build() {
    if (s_screen) return s_screen;
    const theme_style::Settings &ss = theme_style::settings();
    s_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    // The highlight, where Settings puts it: still, at the wheel's centre, rows rolling past.
    s_hl = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_hl);
    lv_obj_set_size(s_hl, ss.hlW, ss.hlH);
    lv_obj_set_style_radius(s_hl, ss.hlRadius, 0);
    lv_obj_set_style_bg_color(s_hl, hex(ss.hlColor), 0);
    lv_obj_set_style_bg_opa(s_hl, ss.hlShow ? (lv_opa_t)ss.hlOpacity : LV_OPA_TRANSP, 0);

    for (int r = 0; r < ROW_COUNT; ++r)
        s_row[r] = add_label(s_screen, theme_font::settings_item(), ss.itemColor, ss.itemOpa);

    if (!s_timer) s_timer = lv_timer_create(watch, 500, nullptr);
    refresh();
    return s_screen;
}

void destroy() {
    if (s_timer) { lv_timer_del(s_timer); s_timer = nullptr; }
    release_art();
    if (!settings_art_in_use() && !s_ring) settings_sprite_release();
    if (s_screen) { lv_obj_del(s_screen); s_screen = nullptr; }
    s_hl = nullptr;
    for (int r = 0; r < ROW_COUNT; ++r) s_row[r] = nullptr;
    s_edit = EDIT_NONE;
}

void onEnter() {
    if (!s_screen) return;
    attach_art();
    s_sel = ROW_ON;
    s_edit = EDIT_NONE;
    refresh();
#ifndef ARDUINO
    // Simulator only: ORB_ALARM_PREVIEW_RINGING=1 puts the ringing panel up (silently) when
    // this screen opens, so --themeshot can photograph it.
    if (getenv("ORB_ALARM_PREVIEW_RINGING")) showRinging();
#endif
}

void onExit() {
    if (!s_screen) return;
    // Leaving half way through setting the time keeps what was there before.
    s_edit = EDIT_NONE;
    release_art();
    // The Settings art is shared with the ringing panel; only hand it back if neither needs it.
    if (!s_ring) settings_sprite_release();
}

void onTurn(int delta) {
    if (!s_screen || delta == 0) return;
    if (s_edit == EDIT_HOUR) {
        s_draft.hour = ((s_draft.hour + delta) % 24 + 24) % 24;
    } else if (s_edit == EDIT_MINUTE) {
        s_draft.minute = ((s_draft.minute + delta) % 60 + 60) % 60;
    } else {
        s_sel += delta > 0 ? 1 : -1;
        if (s_sel < 0) s_sel = 0;
        if (s_sel >= ROW_COUNT) s_sel = ROW_COUNT - 1;
    }
    refresh();
}

void onPress() {
    if (!s_screen) return;
    orb_alarm::Settings s = orb_alarm::settings();
    switch (s_sel) {
        case ROW_ON:
            s.on = !s.on;
            orb_alarm::set(s);
            break;
        case ROW_TIME:
            if (s_edit == EDIT_NONE)        { s_draft = s; s_edit = EDIT_HOUR; }
            else if (s_edit == EDIT_HOUR)   { s_edit = EDIT_MINUTE; }
            else {
                // Setting a time is a way of saying "wake me then", so it switches the alarm on.
                s_draft.on = true;
                s_edit = EDIT_NONE;
                orb_alarm::set(s_draft);
            }
            break;
        case ROW_REPEAT:
            // Every day, Weekdays, Just once. Picked days are set on the phone; a press here
            // moves on from them to Every day.
            s.repeat = s.repeat == orb_alarm::REPEAT_EVERY_DAY ? orb_alarm::REPEAT_WEEKDAYS
                     : s.repeat == orb_alarm::REPEAT_WEEKDAYS  ? orb_alarm::REPEAT_ONCE
                     :                                           orb_alarm::REPEAT_EVERY_DAY;
            orb_alarm::set(s);
            break;
        case ROW_SOUND:
            // Bell or the worn theme's chime, and only when it has one. Any other look's chime
            // is chosen on the phone; a press here goes back to the bell.
            if (s.sound == orb_alarm::SOUND_THEME_CHIME || !alarm_sound::themeChimeAvailable())
                s.sound = orb_alarm::SOUND_BELL;
            else
                s.sound = orb_alarm::SOUND_THEME_CHIME;
            s.chime[0] = 0;
            orb_alarm::set(s);
            break;
        case ROW_TEST:
            orb_alarm::ringNow();
            break;
        case ROW_BACK:
            // To the screen menu, as Settings' Back does.
            s_edit = EDIT_NONE;
            app_shell::setCaptured(false);
            app_shell::openSwitcher();
            return;
    }
    refresh();
}

void showRinging() {
    if (s_ring) return;
    settings_sprite_hold(true);   // no screen's exit may free the art under this panel
    const theme_style::Settings &ss = theme_style::settings();
    s_ring = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_ring);
    lv_obj_set_size(s_ring, 466, 466);
    lv_obj_center(s_ring);
    lv_obj_set_style_bg_color(s_ring, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ring, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_ring, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    add_plate(s_ring);

    // "Press to stop" on the wheel's centre, where the theme's highlight band is; the time
    // above it and the snooze line below, one wheel step away.
    const float step = fmaxf(40.0f, ss.wheelR * sinf(ss.wheelStepDeg * (float)M_PI / 180.0f));
    const int cy = (int)lroundf(ss.wheelCy);

    lv_obj_t *hl = lv_obj_create(s_ring);
    lv_obj_remove_style_all(hl);
    lv_obj_set_size(hl, ss.hlW, ss.hlH);
    lv_obj_set_style_radius(hl, ss.hlRadius, 0);
    lv_obj_set_style_bg_color(hl, hex(ss.hlColor), 0);
    lv_obj_set_style_bg_opa(hl, ss.hlShow ? (lv_opa_t)ss.hlOpacity : LV_OPA_TRANSP, 0);
    lv_obj_align(hl, LV_ALIGN_CENTER, 0, cy);

    // The time, twice the size of the theme's selected-row typeface.
    char t[16];
    time_t now = time(nullptr);
    struct tm ti;
    localtime_r(&now, &ti);
    format_time(t, sizeof(t), ti.tm_hour, ti.tm_min);
    lv_obj_t *tl = add_label(s_ring, theme_font::settings_sel(), ss.selColor, ss.selOpa);
    lv_label_set_text(tl, t);
    lv_obj_align(tl, LV_ALIGN_CENTER, 0, cy - (int)lroundf(step * 1.6f));
    lv_obj_update_layout(tl);
    lv_obj_set_style_transform_pivot_x(tl, lv_obj_get_width(tl) / 2, 0);
    lv_obj_set_style_transform_pivot_y(tl, lv_obj_get_height(tl) / 2, 0);
    lv_obj_set_style_transform_zoom(tl, 512, 0);

    lv_obj_t *stop = add_label(s_ring, theme_font::settings_sel(), ss.selColor, ss.selOpa);
    lv_label_set_text(stop, "Press to stop");
    lv_obj_align(stop, LV_ALIGN_CENTER, 0, cy);

    lv_obj_t *snooze = add_label(s_ring, theme_font::settings_item(), ss.itemColor, ss.itemOpa);
    char sn[32];
    snprintf(sn, sizeof(sn), "Turn to snooze %d min", orb_alarm::SNOOZE_MINUTES);
    lv_label_set_text(snooze, sn);
    lv_obj_align(snooze, LV_ALIGN_CENTER, 0, cy + (int)lroundf(step));

    add_glass(s_ring);
    lv_obj_invalidate(lv_layer_top());
}

void hideRinging() {
    if (!s_ring) return;
    lv_obj_del(s_ring);
    s_ring = nullptr;
    settings_sprite_hold(false);
    lv_obj_invalidate(lv_layer_top());
    lv_obj_invalidate(lv_scr_act());
    if (!settings_art_in_use()) settings_sprite_release();
    if (s_screen) refresh();
}

}  // namespace alarm_view
