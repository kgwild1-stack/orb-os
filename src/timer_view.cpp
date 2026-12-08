// The Timer screen and its "Time's up" panel. See timer_view.h.
//
// Three rows on the Settings wheel, from the same theme numbers as the Alarm screen
// (alarm_view.cpp): the length, Start / Pause / Go on, and Cancel. Press the length to
// change it, turn to set it, press again to keep it.
#include "text_lift.h"   // this fork: words lifted off the dial by a drop shadow
#include "timer_view.h"
#include "settings_art_users.h"   // settings_art_in_use(): one list of who wears the Settings art
#include "orb_timer.h"
#include "alarm.h"            // ringing(): the alarm's panel shares the Settings art
#include "app_shell.h"
#include "settings_sprite.h"
#include "theme_font.h"
#include "theme_style.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace {

lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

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

lv_obj_t *add_highlight(lv_obj_t *parent, const theme_style::Settings &ss) {
    lv_obj_t *hl = lv_obj_create(parent);
    lv_obj_remove_style_all(hl);
    lv_obj_set_size(hl, ss.hlW, ss.hlH);
    lv_obj_set_style_radius(hl, ss.hlRadius, 0);
    lv_obj_set_style_bg_color(hl, hex(ss.hlColor), 0);
    lv_obj_set_style_bg_opa(hl, ss.hlShow ? (lv_opa_t)ss.hlOpacity : LV_OPA_TRANSP, 0);
    lv_obj_align(hl, LV_ALIGN_CENTER, 0, (lv_coord_t)lroundf(ss.wheelCy));
    return hl;
}


void fmt_secs(char *out, size_t n, int s) {
    if (s >= 3600) snprintf(out, n, "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else           snprintf(out, n, "%d:%02d", s / 60, s % 60);
}

// ---- the Timer screen ----------------------------------------------------------------------

// Back last, as Settings ends its list: this screen keeps the knob, and without a row to
// leave by only the rock got out (see alarm_view.cpp). Cancel shows only while a timer is
// running or paused, so the list on screen is built by visible() and s_sel indexes THAT.
// Time and Go are always first and second, so their index is their Row.
enum Row { ROW_TIME = 0, ROW_GO, ROW_CANCEL, ROW_BACK, ROW_COUNT };

lv_obj_t  *s_screen = nullptr;
lv_obj_t  *s_plate = nullptr, *s_glass = nullptr, *s_hl = nullptr;
lv_obj_t  *s_row[ROW_COUNT] = {};
lv_timer_t *s_timer = nullptr;
int        s_sel = ROW_GO;
bool       s_editing = false;
int        s_draftMin = 10;
unsigned   s_seenChanges = ~0u;
int        s_seenLeft = -1;

void row_text(int r, char *out, size_t n) {
    const orb_timer::State st = orb_timer::state();
    char t[16];
    switch (r) {
        case ROW_TIME:
            if (s_editing)                  snprintf(out, n, "Time: <%d> min", s_draftMin);
            else if (st == orb_timer::IDLE) snprintf(out, n, "Time: %d min", orb_timer::length() / 60);
            else { fmt_secs(t, sizeof(t), orb_timer::secondsLeft());
                   snprintf(out, n, st == orb_timer::PAUSED ? "Paused: %s" : "Left: %s", t); }
            break;
        case ROW_GO:
            snprintf(out, n, "%s", st == orb_timer::RUNNING ? "Pause" : st == orb_timer::PAUSED ? "Go on" : "Start");
            break;
        case ROW_CANCEL:
            snprintf(out, n, "Cancel");
            break;
        default:
            snprintf(out, n, "Back");
            break;
    }
}

// The Settings wheel's geometry, exactly as alarm_view.cpp places its rows.
void place_row(lv_obj_t *l, int d, bool sel, const theme_style::Settings &ss) {
    const float angleDeg = fabsf((float)d) * ss.wheelStepDeg;
    if (angleDeg >= 90.0f) { lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_clear_flag(l, LV_OBJ_FLAG_HIDDEN);
    const float a  = angleDeg * (float)M_PI / 180.0f;
    const float sy = ss.wheelCy + (d < 0 ? -1.0f : 1.0f) * ss.wheelR * sinf(a);
    const float sx = ss.wheelRx * (1.0f - cosf(a));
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

int visible(Row *out) {
    int n = 0;
    out[n++] = ROW_TIME;
    out[n++] = ROW_GO;
    if (orb_timer::state() != orb_timer::IDLE) out[n++] = ROW_CANCEL;
    out[n++] = ROW_BACK;
    return n;
}
int row_count() { Row v[ROW_COUNT]; return visible(v); }
Row row_at(int i) {
    Row v[ROW_COUNT];
    const int n = visible(v);
    return v[i < 0 ? 0 : i >= n ? n - 1 : i];
}

void refresh() {
    if (!s_screen) return;
    const theme_style::Settings &ss = theme_style::settings();
    if (s_sel >= row_count()) s_sel = row_count() - 1;
    char buf[48];
    for (int r = 0; r < ROW_COUNT; ++r) {
        row_text(r, buf, sizeof(buf));
        lv_label_set_text(s_row[r], buf);
        lv_obj_add_flag(s_row[r], LV_OBJ_FLAG_HIDDEN);
    }
    Row v[ROW_COUNT];
    const int n = visible(v);
    for (int i = 0; i < n; ++i) place_row(s_row[v[i]], i - s_sel, i == s_sel, ss);
    s_seenChanges = orb_timer::changeCount();
    s_seenLeft = orb_timer::secondsLeft();
}

// The countdown moves on its own, and the phone can start or stop it.
void watch(lv_timer_t *) {
    if (orb_timer::changeCount() != s_seenChanges || orb_timer::secondsLeft() != s_seenLeft) refresh();
}

void attach_art() {
    if (!s_plate) {
        if (const lv_img_dsc_t *plate = settings_custom_plate()) {
            s_plate = lv_img_create(s_screen);
            lv_img_set_src(s_plate, plate);
            lv_obj_center(s_plate);
            lv_obj_move_background(s_plate);
        }
    }
    if (!s_glass) {
        if (const lv_img_dsc_t *ov = settings_glass()) {
            s_glass = lv_img_create(s_screen);
            lv_img_set_src(s_glass, ov);
            lv_obj_center(s_glass);
        }
    }
    if (s_glass) lv_obj_move_foreground(s_glass);
}

void release_art() {
    if (s_plate) { lv_obj_del(s_plate); s_plate = nullptr; }
    if (s_glass) { lv_obj_del(s_glass); s_glass = nullptr; }
}

// ---- the "Time's up" panel -----------------------------------------------------------------

lv_obj_t *s_ring = nullptr;

}  // namespace

namespace timer_view {

lv_obj_t *build() {
    if (s_screen) return s_screen;
    const theme_style::Settings &ss = theme_style::settings();
    s_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);
    s_hl = add_highlight(s_screen, ss);
    for (int r = 0; r < ROW_COUNT; ++r)
        s_row[r] = add_label(s_screen, theme_font::settings_item(), ss.itemColor, ss.itemOpa);
    if (!s_timer) s_timer = lv_timer_create(watch, 250, nullptr);
    refresh();
    return s_screen;
}

void destroy() {
    if (s_timer) { lv_timer_del(s_timer); s_timer = nullptr; }
    release_art();
    if (!settings_art_in_use()) settings_sprite_release();
    if (s_screen) { lv_obj_del(s_screen); s_screen = nullptr; }
    s_hl = nullptr;
    for (int r = 0; r < ROW_COUNT; ++r) s_row[r] = nullptr;
    s_editing = false;
}

void onEnter() {
    if (!s_screen) return;
    attach_art();
    s_sel = ROW_GO;
    s_editing = false;
    refresh();
}

void onExit() {
    if (!s_screen) return;
    s_editing = false;
    release_art();
    if (!orb_alarm::ringing()) settings_sprite_release();
}

void onTurn(int delta) {
    if (!s_screen || delta == 0) return;
    if (s_editing) {
        // A minute at a time up to ten, then five at a time.
        const int step = (s_draftMin + (delta > 0 ? 0 : -1)) < 10 ? 1 : 5;
        s_draftMin += delta > 0 ? step : -step;
        if (s_draftMin < 1) s_draftMin = 1;
        if (s_draftMin > orb_timer::MAX_SECONDS / 60) s_draftMin = orb_timer::MAX_SECONDS / 60;
    } else {
        s_sel += delta > 0 ? 1 : -1;
        if (s_sel < 0) s_sel = 0;
        if (s_sel >= row_count()) s_sel = row_count() - 1;
    }
    refresh();
}

void onPress() {
    if (!s_screen) return;
    const orb_timer::State st = orb_timer::state();
    switch (row_at(s_sel)) {
        case ROW_TIME:
            if (!s_editing) {
                if (st != orb_timer::IDLE) break;          // set the time before starting
                s_draftMin = orb_timer::length() / 60;
                s_editing = true;
            } else {
                s_editing = false;
                orb_timer::setLength(s_draftMin * 60);
                s_sel = ROW_GO;                            // the next press starts it
            }
            break;
        case ROW_GO:
            if (st == orb_timer::RUNNING)     orb_timer::pause();
            else if (st == orb_timer::PAUSED) orb_timer::resume();
            else                              orb_timer::start();
            break;
        case ROW_CANCEL:
            orb_timer::cancel();
            s_sel = ROW_GO;
            break;
        case ROW_BACK:
            // To the screen menu, as Settings' Back does.
            s_editing = false;
            app_shell::setCaptured(false);
            app_shell::openSwitcher();
            return;
        default:
            break;
    }
    refresh();
}

void showRinging() {
    if (s_ring) return;
    const theme_style::Settings &ss = theme_style::settings();
    s_ring = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_ring);
    lv_obj_set_size(s_ring, 466, 466);
    lv_obj_center(s_ring);
    lv_obj_set_style_radius(s_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(s_ring, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ring, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_ring, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    // The look's Settings background behind the words, as the alarm's panel has. Without it
    // the words are the look's ink on black, and a look made for a light dial (Aviator's
    // cream paper, dark brown ink) showed a blank black screen (Kevin, 2026-12-02).
    settings_sprite_hold(true);   // no screen's exit may free the art under this panel
    if (const lv_img_dsc_t *plate = settings_custom_plate()) {
        lv_obj_t *img = lv_img_create(s_ring);
        lv_img_set_src(img, plate);
        lv_obj_center(img);
    }
    add_highlight(s_ring, ss);

    const float step = fmaxf(40.0f, ss.wheelR * sinf(ss.wheelStepDeg * (float)M_PI / 180.0f));
    const int cy = (int)lroundf(ss.wheelCy);

    lv_obj_t *up = add_label(s_ring, theme_font::settings_sel(), ss.selColor, ss.selOpa);
    lv_label_set_text(up, "Time's up");
    lv_obj_align(up, LV_ALIGN_CENTER, 0, cy - (int)lroundf(step * 1.6f));
    lv_obj_update_layout(up);
    lv_obj_set_style_transform_pivot_x(up, lv_obj_get_width(up) / 2, 0);
    lv_obj_set_style_transform_pivot_y(up, lv_obj_get_height(up) / 2, 0);
    lv_obj_set_style_transform_zoom(up, 384, 0);

    lv_obj_t *stop = add_label(s_ring, theme_font::settings_sel(), ss.selColor, ss.selOpa);
    lv_label_set_text(stop, "Press to stop");
    lv_obj_align(stop, LV_ALIGN_CENTER, 0, cy);
    if (const lv_img_dsc_t *ov = settings_glass()) {   // the glass over it all, as on the screens
        lv_obj_t *img = lv_img_create(s_ring);
        lv_img_set_src(img, ov);
        lv_obj_center(img);
    }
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
}

bool ringingShown() { return s_ring != nullptr; }

}  // namespace timer_view
