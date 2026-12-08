// The Weather screen. See forecast_view.h.
//
// Two pages over the Settings look's background: NOW (town, a big temperature and an icon,
// the sky, feels like, then wind, humidity and rain) and THE NEXT 3 DAYS (a row each: day,
// icon, high / low, chance of rain). A press flips between them. Layout from Kevin's Aviator
// mock-up, drawn with the worn look's two Settings typefaces, scaled to size, and its
// colours: the selected-row colour for what matters, the row colour for labels.
#include "text_lift.h"   // this fork: words lifted off the dial by a drop shadow
#include "forecast_view.h"
#include "settings_art_users.h"   // settings_art_in_use()
#include "settings_sprite.h"
#include "theme_font.h"
#include "theme_style.h"
#include "weather.h"
#include "wx_icons.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

// main.cpp and sim_main.cpp: the units and the town the rest of the Orb uses.
bool host_wx_is_imperial();
bool host_location_name(char *out, size_t n);

namespace {

lv_color_t hex(uint32_t c) { return lv_color_hex(c); }

// ---- the screen's objects ----------------------------------------------------------------

lv_obj_t *s_screen = nullptr, *s_plate = nullptr, *s_glass = nullptr;
lv_obj_t *s_now = nullptr, *s_days = nullptr, *s_wait = nullptr;

// now
lv_obj_t *s_town, *s_sub, *s_temp, *s_degRing, *s_icon, *s_cond, *s_feels, *s_hint;
lv_obj_t *s_colLbl[3], *s_colVal[3], *s_div[2], *s_rule;
// days
lv_obj_t *s_town2, *s_sub2, *s_hint2;
lv_obj_t *s_day[3], *s_dayIcon[3], *s_hilo[3], *s_rain[3], *s_dayRule[4];

lv_timer_t *s_timer = nullptr;
bool     s_showDays = false;
uint32_t s_seen = 0;

// ---- helpers -------------------------------------------------------------------------------

lv_obj_t *page(lv_obj_t *parent) {
    lv_obj_t *p = lv_obj_create(parent);
    lv_obj_remove_style_all(p);
    lv_obj_set_size(p, 466, 466);
    lv_obj_center(p);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return p;
}

lv_obj_t *label(lv_obj_t *parent) {
    lv_obj_t *l = lv_label_create(parent);
    text_lift::apply(l);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(l, "");
    return l;
}

lv_obj_t *line_obj(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}

lv_obj_t *icon_obj(lv_obj_t *parent) {
    lv_obj_t *i = lv_img_create(parent);
    lv_obj_set_style_img_recolor_opa(i, LV_OPA_COVER, 0);   // an alpha mask takes this colour
    return i;
}

// A look's typeface is baked at one size; this scales it to `px` tall. Kept between half
// and three times, past which a bitmap face stops looking like itself.
int zoom_for(const lv_font_t *f, int px) {
    const int lh = lv_font_get_line_height(f);
    int z = lh > 0 ? 256 * px / lh : 256;
    return z < 128 ? 128 : z > 768 ? 768 : z;
}

// Set a label's face, colour, text and size, and centre it on (x, y) from the middle of the
// dial. `maxW` is the widest it may look once scaled; longer text ends in "...".
void put(lv_obj_t *l, const lv_font_t *f, uint32_t color, int opa, const char *text,
         int px, int x, int y, int maxW = 0) {
    const int z = zoom_for(f, px);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, hex(color), 0);
    lv_obj_set_style_text_opa(l, (lv_opa_t)opa, 0);
    if (maxW > 0) {
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_width(l, LV_SIZE_CONTENT);
        lv_label_set_text(l, text);
        lv_obj_update_layout(l);
        const int limit = maxW * 256 / z;
        if (lv_obj_get_width(l) > limit) lv_obj_set_width(l, limit);
    } else {
        lv_label_set_text(l, text);
    }
    lv_obj_align(l, LV_ALIGN_CENTER, x, y);
    lv_obj_update_layout(l);
    lv_obj_set_style_transform_pivot_x(l, lv_obj_get_width(l) / 2, 0);
    lv_obj_set_style_transform_pivot_y(l, lv_obj_get_height(l) / 2, 0);
    lv_obj_set_style_transform_zoom(l, (lv_coord_t)z, 0);
}

// Width on screen once scaled.
int shown_width(lv_obj_t *l) {
    return lv_obj_get_width(l) * lv_obj_get_style_transform_zoom(l, 0) / 256;
}

bool has_degree(const lv_font_t *f) {
    lv_font_glyph_dsc_t g;
    return lv_font_get_glyph_dsc(f, &g, 0x00B0, 0) && g.box_w > 0;
}

void upper(char *s) { for (; *s; ++s) if (*s >= 'a' && *s <= 'z') *s -= 32; }

const char *cardinal(int deg) {
    static const char *const N[] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    return N[((deg % 360 + 360) % 360 + 22) / 45 % 8];
}

wx_icons::Kind kind_for(int code) {
    if (code == 0) return wx_icons::SUN;
    if (code <= 2) return wx_icons::PARTLY;
    if (code == 3) return wx_icons::CLOUD;
    if (code == 45 || code == 48) return wx_icons::FOG;
    if ((code >= 71 && code <= 77) || code == 85 || code == 86) return wx_icons::SNOW;
    if (code >= 95) return wx_icons::STORM;
    return wx_icons::RAIN;                     // drizzle, rain, showers
}

int temp_of(float c, bool f) { return (int)lroundf(f ? c * 1.8f + 32.0f : c); }

// ---- drawing -------------------------------------------------------------------------------

void refresh() {
    if (!s_screen) return;
    WeatherSnapshot w;
    const bool have = weather_get(w) && w.valid;
    const bool imp = host_wx_is_imperial();
    char town[64] = "";
    host_location_name(town, sizeof(town));
    if (char *comma = strchr(town, ',')) *comma = 0;
    upper(town);
    // Anything that changes what is drawn; cheap enough to work out every couple of seconds.
    uint32_t sig = have ? (uint32_t)(w.tempC * 10) * 31u + (uint32_t)w.code * 7u + (uint32_t)w.humidity
                          + (uint32_t)(w.windKmh * 10) * 13u + (uint32_t)w.dayCount : 1u;
    for (const char *p = town; *p; ++p) sig = sig * 33u + (uint8_t)*p;
    for (const char *p = have ? w.updated : ""; *p; ++p) sig = sig * 33u + (uint8_t)*p;
    sig = sig * 2u + (imp ? 1u : 0u);
    sig = sig * 2u + (s_showDays ? 1u : 0u);
    if (sig == s_seen) return;
    s_seen = sig;

    const theme_style::Settings &ss = theme_style::settings();
    const lv_font_t *big = theme_font::settings_sel(), *small = theme_font::settings_item();
    const uint32_t ink = ss.selColor, soft = ss.itemColor;
    const int inkOpa = ss.selOpa, softOpa = ss.itemOpa;
    const char *deg = has_degree(big) ? "\xC2\xB0" : "";
    const char *degS = has_degree(small) ? "\xC2\xB0" : "";

    if (!have) {
        lv_obj_add_flag(s_now, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(s_days, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(s_wait, LV_OBJ_FLAG_HIDDEN);
        put(s_wait, small, ink, inkOpa, "Waiting for the weather", 24, 0, 0, 340);
        return;
    }
    lv_obj_add_flag(s_wait, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_showDays ? s_days : s_now, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(s_showDays ? s_now : s_days, LV_OBJ_FLAG_HIDDEN);
    char b[48];

    if (!s_showDays) {
        // Hung from the look's own Settings row: where its menu puts the selected line, the
        // sky goes, so a look with a band painted there (Aviator's brass bar) frames it rather
        // than cutting through the numbers. Most looks put that row at the middle.
        const int cy = (int)lroundf(ss.wheelCy) < -10 ? -10 : (int)lroundf(ss.wheelCy) > 62 ? 62 : (int)lroundf(ss.wheelCy);
        put(s_town, big, ink, inkOpa, town[0] ? town : "LOCAL WEATHER", 26, 0, -160, 320);
        put(s_sub, small, soft, softOpa, town[0] ? "LOCAL WEATHER" : "", 15, 0, -131);

        // The temperature and the icon side by side, centred together.
        snprintf(b, sizeof(b), "%d%s", temp_of(w.tempC, imp), deg);
        put(s_temp, big, ink, inkOpa, b, 96, 0, cy - 76);
        const int tw = shown_width(s_temp), iw = 72, gap = 16, total = tw + gap + iw;
        lv_obj_align(s_temp, LV_ALIGN_CENTER, -total / 2 + tw / 2, cy - 76);
        // A face without a degree sign gets a drawn one: a small ring at the figure's shoulder.
        if (!*deg) {
            lv_obj_clear_flag(s_degRing, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_style_border_color(s_degRing, hex(ink), 0);
            lv_obj_align(s_degRing, LV_ALIGN_CENTER, -total / 2 + tw + 4, cy - 106);
        } else {
            lv_obj_add_flag(s_degRing, LV_OBJ_FLAG_HIDDEN);
        }
        lv_img_set_src(s_icon, wx_icons::icon72(kind_for(w.code)));
        lv_obj_set_style_img_recolor(s_icon, hex(ink), 0);
        lv_obj_set_style_img_opa(s_icon, (lv_opa_t)inkOpa, 0);
        lv_obj_align(s_icon, LV_ALIGN_CENTER, total / 2 - iw / 2, cy - 76);

        snprintf(b, sizeof(b), "%s", weather_condition(w.code));
        upper(b);
        put(s_cond, big, ink, inkOpa, b, 26, 0, cy, 340);
        snprintf(b, sizeof(b), "FEELS LIKE %d%s", temp_of(w.feelsC, imp), degS);
        put(s_feels, small, soft, softOpa, b, 17, 0, cy + 30);

        // Below a low band (Aviator's) the dial narrows: the row of three moves up under the
        // feels-like line without its rule, and closes in, so it stays inside the bezel.
        const bool tight = cy > 30;
        const int lblY = cy + (tight ? 52 : 70), valY = cy + (tight ? 76 : 96), step = tight ? 100 : 112;
        if (tight) lv_obj_add_flag(s_rule, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(s_rule, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(s_rule, 330, 1);
        lv_obj_set_style_bg_color(s_rule, hex(soft), 0);
        lv_obj_set_style_bg_opa(s_rule, LV_OPA_50, 0);
        lv_obj_align(s_rule, LV_ALIGN_CENTER, 0, cy + 52);

        // The wind's unit rides in its label, so the figure fits under it in any look.
        const char *const LBL[3] = { imp ? "WIND MPH" : "WIND KM/H", "HUMIDITY", "RAIN" };
        char val[3][20];
        snprintf(val[0], sizeof(val[0]), "%s %d", cardinal(w.windDeg),
                 (int)lroundf(imp ? w.windKmh * 0.621371f : w.windKmh));
        snprintf(val[1], sizeof(val[1]), "%d%%", w.humidity);
        snprintf(val[2], sizeof(val[2]), "%d%%", w.dayCount > 0 ? w.days[0].rainChance : 0);
        for (int c = 0; c < 3; ++c) {
            const int x = (c - 1) * step;
            put(s_colLbl[c], small, soft, softOpa, LBL[c], 14, x, lblY);
            put(s_colVal[c], big, ink, inkOpa, val[c], 23, x, valY, step - 8);
        }
        for (int d = 0; d < 2; ++d) {
            lv_obj_set_size(s_div[d], 1, 48);
            lv_obj_set_style_bg_color(s_div[d], hex(soft), 0);
            lv_obj_set_style_bg_opa(s_div[d], LV_OPA_50, 0);
            lv_obj_align(s_div[d], LV_ALIGN_CENTER, d ? step / 2 : -step / 2, (lblY + valY) / 2);
        }
        // The hint, if it still fits inside the dial below the numbers.
        const int hintY = valY + 40;
        const bool hintFits = hintY <= 158;
        put(s_hint, small, soft, softOpa, w.dayCount > 1 && hintFits ? "PRESS FOR 3 DAYS" : "", 14, 0, hintY);
    } else {
        put(s_town2, big, ink, inkOpa, town[0] ? town : "THE WEATHER", 26, 0, -160, 320);
        put(s_sub2, small, soft, softOpa, "THE NEXT 3 DAYS", 15, 0, -131);
        for (int r = 0; r < 3; ++r) {
            const int y = -78 + r * 66;
            const int i = r + 1;                 // days[0] is today
            const bool ok = i < w.dayCount;
            lv_obj_set_size(s_dayRule[r], 340, 1);
            lv_obj_set_style_bg_color(s_dayRule[r], hex(soft), 0);
            lv_obj_set_style_bg_opa(s_dayRule[r], LV_OPA_50, 0);
            lv_obj_align(s_dayRule[r], LV_ALIGN_CENTER, 0, y - 33);
            if (!ok) {
                lv_label_set_text(s_day[r], ""); lv_label_set_text(s_hilo[r], ""); lv_label_set_text(s_rain[r], "");
                lv_obj_add_flag(s_dayIcon[r], LV_OBJ_FLAG_HIDDEN);
                continue;
            }
            snprintf(b, sizeof(b), "%s", weather_day_name(w.days[i].date));
            upper(b);
            put(s_day[r], big, ink, inkOpa, b, 24, -128, y);
            lv_obj_clear_flag(s_dayIcon[r], LV_OBJ_FLAG_HIDDEN);
            lv_img_set_src(s_dayIcon[r], wx_icons::icon44(kind_for(w.days[i].code)));
            lv_obj_set_style_img_recolor(s_dayIcon[r], hex(ink), 0);
            lv_obj_set_style_img_opa(s_dayIcon[r], (lv_opa_t)inkOpa, 0);
            lv_obj_align(s_dayIcon[r], LV_ALIGN_CENTER, -62, y);
            snprintf(b, sizeof(b), "%d%s / %d%s", temp_of(w.days[i].tempMaxC, imp), degS,
                     temp_of(w.days[i].tempMinC, imp), degS);
            put(s_hilo[r], big, ink, inkOpa, b, 25, 34, y, 150);
            snprintf(b, sizeof(b), "%d%%", w.days[i].rainChance);
            put(s_rain[r], small, soft, softOpa, b, 17, 134, y);
        }
        lv_obj_set_size(s_dayRule[3], 340, 1);
        lv_obj_set_style_bg_color(s_dayRule[3], hex(soft), 0);
        lv_obj_set_style_bg_opa(s_dayRule[3], LV_OPA_50, 0);
        lv_obj_align(s_dayRule[3], LV_ALIGN_CENTER, 0, -78 + 3 * 66 - 33);
        put(s_hint2, small, soft, softOpa, "PRESS FOR NOW", 14, 0, 150);
    }
}

// The forecast arrives every few minutes, and Settings can change the units or the town.
void watch(lv_timer_t *) { refresh(); }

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

}  // namespace

namespace forecast_view {

lv_obj_t *build() {
    if (s_screen) return s_screen;
    s_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    s_now = page(s_screen);
    s_town = label(s_now); s_sub = label(s_now); s_temp = label(s_now);
    s_degRing = lv_obj_create(s_now);
    lv_obj_remove_style_all(s_degRing);
    lv_obj_set_size(s_degRing, 16, 16);
    lv_obj_set_style_radius(s_degRing, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(s_degRing, 4, 0);
    lv_obj_add_flag(s_degRing, LV_OBJ_FLAG_HIDDEN);
    s_icon = icon_obj(s_now);
    s_cond = label(s_now); s_feels = label(s_now);
    s_rule = line_obj(s_now);
    for (int c = 0; c < 3; ++c) { s_colLbl[c] = label(s_now); s_colVal[c] = label(s_now); }
    for (int d = 0; d < 2; ++d) s_div[d] = line_obj(s_now);
    s_hint = label(s_now);

    s_days = page(s_screen);
    s_town2 = label(s_days); s_sub2 = label(s_days);
    for (int r = 0; r < 4; ++r) s_dayRule[r] = line_obj(s_days);
    for (int r = 0; r < 3; ++r) {
        s_day[r] = label(s_days); s_dayIcon[r] = icon_obj(s_days);
        s_hilo[r] = label(s_days); s_rain[r] = label(s_days);
    }
    s_hint2 = label(s_days);
    lv_obj_add_flag(s_days, LV_OBJ_FLAG_HIDDEN);

    s_wait = label(s_screen);
    s_seen = 0;
    if (!s_timer) s_timer = lv_timer_create(watch, 2000, nullptr);
    refresh();
    return s_screen;
}

void destroy() {
    if (s_timer) { lv_timer_del(s_timer); s_timer = nullptr; }
    release_art();
    if (!settings_art_in_use()) settings_sprite_release();
    if (s_screen) { lv_obj_del(s_screen); s_screen = nullptr; }
    s_now = s_days = s_wait = nullptr;
    s_showDays = false;
}

void onEnter() {
    if (!s_screen) return;
    attach_art();
    s_showDays = false;            // always arrive on today
    s_seen = 0;
    refresh();
}

void onExit() {
    if (!s_screen) return;
    release_art();
    // As the Timer does: the screen being left is still current here, so the shared check
    // would always say "in use". Only the alarm's panel can still be showing the picture.
    if (!orb_alarm::ringing()) settings_sprite_release();
}

void onPress() {
    if (!s_screen) return;
    s_showDays = !s_showDays;
    refresh();
}

}  // namespace forecast_view
