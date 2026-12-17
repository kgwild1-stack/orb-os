// QR codes for joining setup and for the phone control page. See phone_qr.h.
#include "text_lift.h"   // this fork: words lifted off the dial by a drop shadow
#include "phone_qr.h"
#include "settings_view.h"    // openWifiSetupPrompt(): the knob's choice, a press from setup
#include "settings_art_users.h"   // settings_art_in_use(): one list of who wears the Settings art
#include "alarm.h"            // ringing(): the ringing panel shares the Settings art
#include "app_shell.h"        // index() and the Slot names, to know whose art is on screen
#include "config.h"           // ORB_MDNS_ADDR
#include "settings_sprite.h"  // the Settings screen's themed background and glass
#include "theme_font.h"       // the Settings screen's typefaces
#include "theme_style.h"      // the Settings screen's colours
#include "home_guide_pics.h"  // this fork: the Home Screen guide's pictures (tools/make_home_guide_pics.py)
#include "orb_timer.h"        // ringing(): the guide never takes the screen from a ringing timer
#include "display.h"          // noteActivity(): wake a dimmed screen for the guide
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <initializer_list>

#ifdef ARDUINO
#include <Arduino.h>
#include <Preferences.h>
#include "phone_page.h"       // startScreen(): where a press goes after the first-time code
#include <WiFi.h>
#endif

namespace phone_qr {

// Wi-Fi QR format, open network: WIFI:T:nopass;S:<name>;; The name has none of the
// characters the format asks to escape (\ ; , : "). It must match autoConnect() in main.cpp.
const char *const JOIN_TEXT   = "WIFI:T:nopass;S:The Orb Setup;;";
const char *const CONTROL_URL = "http://" ORB_MDNS_ADDR "/";

}  // namespace phone_qr

namespace {

// The quiet border a scanner needs around a code. Four modules is the standard; a module
// here is 4 to 6 px, so 14 px leaves room to spare.
constexpr int QUIET_PX = 14;

lv_obj_t *add_text(lv_obj_t *parent, const char *text, const lv_font_t *font,
                   lv_color_t color, int y, int width = 320) {
    lv_obj_t *l = lv_label_create(parent);
    text_lift::apply(l);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, width);
    lv_obj_align(l, LV_ALIGN_CENTER, 0, y);
    return l;
}

// Where the control code sends a phone: the Orb's own address on the home network, never its
// .local name. The name is looked up by multicast, which mesh Wi-Fi (TP-Link Deco, found
// 2026-12-01) drops often enough that a phone holding the name would intermittently lose the
// Orb while its address kept working. A Home Screen icon keeps whatever this code says, so it
// has to be the address. The simulator has no address of its own and keeps the name.
void control_url(char *out, size_t n) {
#ifdef ARDUINO
    if (WiFi.status() == WL_CONNECTED) {
        snprintf(out, n, "http://%s/", WiFi.localIP().toString().c_str());
        return;
    }
#endif
    snprintf(out, n, "%s", phone_qr::CONTROL_URL);
}
// The line under the code: the address itself, for typing into Safari if the camera won't.
void control_addr(char *out, size_t n) {
#ifdef ARDUINO
    if (WiFi.status() == WL_CONNECTED) { snprintf(out, n, "%s", WiFi.localIP().toString().c_str()); return; }
#endif
    snprintf(out, n, "%s", ORB_MDNS_ADDR);
}

bool on_home_network() {
#ifdef ARDUINO
    return WiFi.status() == WL_CONNECTED;
#else
    return true;   // the simulator stands in for a connected Orb
#endif
}

// ---- the Phone screen ---------------------------------------------------------------------

lv_obj_t   *s_screen = nullptr;
lv_obj_t   *s_plate = nullptr, *s_glass = nullptr;
lv_obj_t   *s_title = nullptr, *s_code = nullptr, *s_addr = nullptr;
lv_timer_t *s_timer = nullptr;
char        s_urlShown[48] = "";   // what the code on screen says now
enum Shown { SHOWN_NONE = -1, SHOWN_OFFLINE, SHOWN_PAUSE, SHOWN_CODE };
Shown       s_shown = SHOWN_NONE;

// Right after setup the Orb restarts onto the home network within seconds, but the phone
// that did the setup is still on "The Orb Setup", which has just vanished. It takes the
// phone a while to notice and rejoin home WiFi, and a code scanned before then opens a
// blank page (seen on the first real run, 2026-12-01). So after setup the screen says
// "Connected!" first, and the code follows once the phone has had time to get home.
constexpr uint32_t AFTER_SETUP_PAUSE_MS = 15000;
bool        s_pauseNext  = false;   // the next entry is the one straight after setup
uint32_t    s_pauseUntil = 0;       // lv_tick_get() time the pause ends; 0 = no pause

// Setup mode: the JOIN page instead of the control code. See openSetup() in phone_qr.h.
bool        s_setup = false;
lv_obj_t   *s_join  = nullptr;      // plain black, over everything else on this screen

// Guide mode: the Home Screen guide, a picture of each of the four taps in Safari. Safari's
// own menus cover the phone app's guide, but not the Orb, so the Orb shows them while the
// phone does it (Kevin, 2026-12-16; agreed on the Orb Hub mockup canvas). See phoneReport()
// in phone_qr.h for when it starts and stops. It stays on each tap until the knob turns: the
// first build moved on every 6 s, faster than anyone could follow on the phone (Kevin's gift6
// test, 2026-12-16), so gift7 says "Turn the knob for the next step" instead.
constexpr uint32_t GUIDE_MAX_MS     = 600000;   // no turn for 10 minutes: back to the clock
constexpr uint32_t GUIDE_ALL_SET_MS = 5000;     // "All set!" shows this long
constexpr uint32_t CODE_WAIT_MS     = 6000;     // a scanned code waits this long for the phone's report
constexpr int      GUIDE_ALL_SET    = 4;        // the step after the four taps
// Laid out for the round glass, inside a look's painted dial ring (about 210 px out from the
// centre on Aviator): the hint in two short lines at the top, the picture (150 x 219) under it,
// then the words and dots as before.
constexpr int      HINT_Y = -160, HINT_W = 260, PIC_Y = -24, SUB_W = 240;
struct GuideText { const char *title, *sub, *hint; };
const GuideText GUIDE[] = {
    // Safari's menu is three lines inside the address bar, at its left (Kevin's iPhone,
    // 2026-12-16); gift6 said bottom right.
    {"Tap the menu",       "Three lines, left of the address", "Turn the knob\nfor the next step"},
    {"Tap Share",          "In the menu that opens",           "Turn the knob\nfor the next step"},
    {"Add to Home Screen", "Scroll down, then tap it",         "Turn the knob\nfor the next step"},
    {"Tap Add",            "At the top right",                 "Last step\nTurn back to see the others"},
    {"All set!",           "Open the Orb from its icon",       ""},
};
const lv_img_dsc_t *const GUIDE_PIC[] = {
    &home_guide_step1, &home_guide_step2, &home_guide_step3, &home_guide_step4, &home_guide_allset,
};
bool        s_guide = false;
int         s_step = 0, s_stepDrawn = -1;
uint32_t    s_guideStart = 0, s_stepAt = 0;
lv_obj_t   *s_pic = nullptr;
lv_obj_t   *s_hint = nullptr;       // "Turn the knob for the next step", above the picture
lv_obj_t   *s_dots[4] = {};
// A phone loaded the page while the control code was up. Its report (in Safari, or from the
// Home Screen) says what comes next; a phone that never reports leaves as a press would.
bool        s_codeScanned = false;
uint32_t    s_scannedAt = 0;
bool        s_fromSettings = false;   // a press goes back to Settings (opened from there)

// "Don't show the guide by itself any more": set once the app has been opened from a Home
// Screen, or a press has stopped the guide. Kept in NVS; a reset clears it.
int         s_noGuide = -1;           // -1 not read yet
bool        no_guide();
void        set_no_guide();


void leave();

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
    // The code goes over the glass: a tint or a reflection across it is what stops a camera
    // reading it.
    if (s_code) lv_obj_move_foreground(s_code);
    if (s_pic) lv_obj_move_foreground(s_pic);   // the guide's picture too, for the same reason
}

void release_art() {
    if (s_plate) { lv_obj_del(s_plate); s_plate = nullptr; }
    if (s_glass) { lv_obj_del(s_glass); s_glass = nullptr; }
}

bool pausing() {
    if (!s_pauseUntil) return false;
    if ((int32_t)(s_pauseUntil - lv_tick_get()) > 0) return true;
    s_pauseUntil = 0;
    return false;
}

// The widest of the Settings typefaces that fits, else a plain one: themes' fonts differ a lot.
const lv_font_t *fitting(const char *text, int width, const lv_font_t *a, const lv_font_t *b) {
    for (const lv_font_t *f : {a, b}) {
        lv_point_t sz;
        lv_txt_get_size(&sz, text, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= width) return f;
    }
    return &lv_font_montserrat_20;
}

// The largest of the theme's item font and Montserrat 18, 16 and 14 that fits on one line.
const lv_font_t *fitting_small(const char *text, int width) {
    for (const lv_font_t *f : {theme_font::settings_item(), &lv_font_montserrat_18,
                               &lv_font_montserrat_16, &lv_font_montserrat_14}) {
        lv_point_t sz;
        lv_txt_get_size(&sz, text, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (sz.x <= width) return f;
    }
    return &lv_font_montserrat_14;
}

void draw_guide() {
    if (s_stepDrawn == s_step) return;
    s_stepDrawn = s_step;
    const theme_style::Settings &ss = theme_style::settings();
    lv_obj_add_flag(s_code, LV_OBJ_FLAG_HIDDEN);
    lv_img_set_src(s_pic, GUIDE_PIC[s_step]);
    lv_obj_clear_flag(s_pic, LV_OBJ_FLAG_HIDDEN);
    // Laid out for the round glass: picture above centre, words below where the circle is
    // still about 400 px wide, the dots where it is 280.
    const GuideText &g = GUIDE[s_step];
    lv_obj_set_width(s_title, 380);
    lv_obj_set_style_text_font(s_title, fitting(g.title, 380, theme_font::settings_sel(), theme_font::settings_item()), 0);
    lv_obj_align(s_title, LV_ALIGN_CENTER, 0, 120);
    lv_label_set_text(s_title, g.title);
    lv_obj_set_width(s_addr, SUB_W);
    lv_obj_set_style_text_font(s_addr, fitting_small(g.sub, SUB_W), 0);
    lv_obj_align(s_addr, LV_ALIGN_CENTER, 0, 158);
    lv_obj_set_style_text_opa(s_addr, LV_OPA_COVER, 0);   // an instruction, not an aside
    lv_label_set_text(s_addr, g.sub);
    if (*g.hint) {
        lv_obj_set_style_text_color(s_hint, lv_color_hex(ss.selColor), 0);
        lv_label_set_text(s_hint, g.hint);
        lv_obj_clear_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_hint);
    } else {
        lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 4; ++i) {
        if (s_step == GUIDE_ALL_SET) { lv_obj_add_flag(s_dots[i], LV_OBJ_FLAG_HIDDEN); continue; }
        lv_obj_clear_flag(s_dots[i], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == s_step ? ss.selColor : ss.itemColor), 0);
        lv_obj_set_style_bg_opa(s_dots[i], i == s_step ? LV_OPA_COVER : LV_OPA_40, 0);
    }
}

void hide_guide() {
    if (!s_pic || lv_obj_has_flag(s_pic, LV_OBJ_FLAG_HIDDEN)) return;   // not drawn
    s_stepDrawn = -1;
    lv_obj_add_flag(s_pic, LV_OBJ_FLAG_HIDDEN);
    if (s_hint) lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    for (lv_obj_t *d : s_dots) if (d) lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(s_title, 320);
    lv_obj_set_width(s_addr, 320);
    lv_obj_set_style_text_font(s_addr, theme_font::settings_item(), 0);   // as build() made it
    lv_obj_set_style_text_opa(s_addr, (lv_opa_t)(theme_style::settings().itemOpa * 3 / 4), 0);
}

void refresh() {
    if (!s_screen) return;
    if (s_guide && !s_setup) {
        lv_obj_add_flag(s_join, LV_OBJ_FLAG_HIDDEN);
        draw_guide();
        s_shown = SHOWN_NONE;   // the code side is redrawn from scratch when the guide ends
        return;
    }
    hide_guide();
    if (s_setup) {
        lv_obj_clear_flag(s_join, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(s_join);
        s_shown = SHOWN_NONE;   // redraw the control side from scratch when setup ends
        return;
    }
    lv_obj_add_flag(s_join, LV_OBJ_FLAG_HIDDEN);
    const Shown want = !on_home_network() ? SHOWN_OFFLINE : pausing() ? SHOWN_PAUSE : SHOWN_CODE;
    if (want == SHOWN_CODE) {
        // The address can change (a new router, a lease that ran out), so the code is checked
        // every pass, not only when the screen changes state.
        char url[48];
        control_url(url, sizeof(url));
        if (strcmp(url, s_urlShown) != 0) {
            snprintf(s_urlShown, sizeof(s_urlShown), "%s", url);
            if (lv_obj_t *qr = lv_obj_get_child(s_code, 0)) lv_qrcode_update(qr, url, strlen(url));
            char addr[40];
            control_addr(addr, sizeof(addr));
            lv_label_set_text(s_addr, addr);
        }
    }
    if (want == s_shown) return;
    s_shown = want;
    if (want == SHOWN_CODE) {
        lv_obj_set_style_text_font(s_title, theme_font::settings_item(), 0);
        lv_obj_align(s_title, LV_ALIGN_CENTER, 0, 116);
        lv_obj_align(s_addr, LV_ALIGN_CENTER, 0, 154);
        lv_label_set_text(s_title, "Scan to control");
        lv_obj_clear_flag(s_code, LV_OBJ_FLAG_HIDDEN);
        char addr[40];
        control_addr(addr, sizeof(addr));
        lv_label_set_text(s_addr, addr);
        return;
    }
    // Without the code, the main line sits where the theme paints its highlight band (the
    // Settings wheel's centre), as the alarm's "Press to stop" does, and the other below it.
    const int cy = (int)lroundf(theme_style::settings().wheelCy);
    lv_obj_add_flag(s_code, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_text_font(s_title, theme_font::settings_sel(), 0);
    lv_obj_align(s_title, LV_ALIGN_CENTER, 0, cy);
    lv_obj_align(s_addr, LV_ALIGN_CENTER, 0, cy + 44);
    if (want == SHOWN_PAUSE) {
        lv_label_set_text(s_title, "Connected!");
        lv_label_set_text(s_addr, "Just a moment");
    } else {
        lv_label_set_text(s_title, "Not on WiFi yet");
        lv_label_set_text(s_addr, "Settings > WiFi");
    }
}

void end_guide(bool andLeave) {
    if (!s_guide) return;
    s_guide = false;
    app_shell::setCaptured(false);
    refresh();
    if (andLeave) leave();
}

// Once a second while the Phone screen is built.
void guide_tick() {
    const uint32_t now = lv_tick_get();
    if (s_codeScanned && now - s_scannedAt > CODE_WAIT_MS) {   // the phone never said: leave
        s_codeScanned = false;
        if (!s_guide && app_shell::index() == app_shell::APP_PHONE) leave();
    }
    if (!s_guide) return;
    if (s_step == GUIDE_ALL_SET) { if (now - s_stepAt > GUIDE_ALL_SET_MS) end_guide(true); return; }
    if (now - s_stepAt > GUIDE_MAX_MS) { end_guide(true); return; }   // s_stepAt: the last turn
}

void watch(lv_timer_t *) { guide_tick(); refresh(); }

void start_guide() {
    const uint32_t now = lv_tick_get();
    s_guide = true;
    s_step = 0;
    s_stepDrawn = -1;
    s_guideStart = s_stepAt = now;
#ifdef ARDUINO
    display::noteActivity();   // wake a dimmed screen: this is for someone holding a phone
#endif
    if (app_shell::index() == app_shell::APP_PHONE && s_screen) {
        app_shell::setCaptured(true);
        refresh();
    } else {
        // Deferred, as openFromSettings() is: a web handler should not switch screens under LVGL.
        lv_async_call([](void *) { app_shell::selectApp(app_shell::APP_PHONE); }, nullptr);
    }
}

}  // namespace

namespace phone_qr {

lv_obj_t *addCode(lv_obj_t *parent, const char *text, int size) {
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, size, size);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_bg_color(card, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t *qr = lv_qrcode_create(card, size - 2 * QUIET_PX, lv_color_black(), lv_color_white());
    lv_qrcode_update(qr, text, strlen(text));
    lv_obj_center(qr);
    return card;
}

void buildJoinPage(lv_obj_t *page) {
    // Laid out for the round glass: the widest line sits where the circle is widest, and
    // nothing comes within the bezel. At 150 px above centre the chord is still 356 px.
    const lv_color_t white = lv_color_white();
    const lv_color_t grey  = lv_color_hex(0x8A8A8A);
    add_text(page, "Scan with your phone's camera", &lv_font_montserrat_20, white, -150, 340);
    lv_obj_t *code = addCode(page, JOIN_TEXT, 184);
    lv_obj_align(code, LV_ALIGN_CENTER, 0, -26);
    add_text(page, "or join \"The Orb Setup\"", &lv_font_montserrat_18, grey, 92, 360);
    add_text(page, "A setup page opens by itself.", &lv_font_montserrat_18, grey, 118, 360);
    // The code comes first after a reset; a press goes to the choice of setting it up with
    // the knob instead.
    add_text(page, "Or push to use the knob", &lv_font_montserrat_20, white, 160, 320);
}

lv_obj_t *build() {
    if (s_screen) return s_screen;
    const theme_style::Settings &ss = theme_style::settings();
    s_screen = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    // Nothing above the code: the Settings background a theme lends this screen usually has
    // its own title painted across the top. Both lines go underneath, inside the bezel.
    s_code  = addCode(s_screen, CONTROL_URL, 196);
    lv_obj_align(s_code, LV_ALIGN_CENTER, 0, -14);
    s_title = add_text(s_screen, "", theme_font::settings_item(), lv_color_hex(ss.selColor), 116, 320);
    s_addr  = add_text(s_screen, "", theme_font::settings_item(), lv_color_hex(ss.itemColor), 154, 320);
    lv_obj_set_style_text_opa(s_addr, (lv_opa_t)(ss.itemOpa * 3 / 4), 0);

    // The Home Screen guide: a picture and four dots, hidden until guide mode.
    s_pic = lv_img_create(s_screen);
    lv_obj_align(s_pic, LV_ALIGN_CENTER, 0, PIC_Y);
    lv_obj_add_flag(s_pic, LV_OBJ_FLAG_HIDDEN);
    s_hint = add_text(s_screen, "", &lv_font_montserrat_18, lv_color_hex(ss.selColor), HINT_Y, HINT_W);
    lv_label_set_long_mode(s_hint, LV_LABEL_LONG_WRAP);   // two lines, split where the text says
    lv_obj_add_flag(s_hint, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < 4; ++i) {
        lv_obj_t *d = lv_obj_create(s_screen);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_clear_flag(d, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(d, LV_ALIGN_CENTER, (i - 1) * 22 - 11, 190);
        lv_obj_add_flag(d, LV_OBJ_FLAG_HIDDEN);
        s_dots[i] = d;
    }

    // The setup code, as the first-boot page always showed it: plain black, no theme art.
    s_join = lv_obj_create(s_screen);
    lv_obj_remove_style_all(s_join);
    lv_obj_set_size(s_join, lv_pct(100), lv_pct(100));
    lv_obj_center(s_join);
    lv_obj_set_style_bg_color(s_join, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_join, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_join, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    buildJoinPage(s_join);
    lv_obj_add_flag(s_join, LV_OBJ_FLAG_HIDDEN);

    s_shown = SHOWN_NONE;
    snprintf(s_urlShown, sizeof(s_urlShown), "%s", CONTROL_URL);   // what addCode() just drew
    refresh();
    if (!s_timer) s_timer = lv_timer_create(watch, 1000, nullptr);
    return s_screen;
}

void destroy() {
    if (s_timer) { lv_timer_del(s_timer); s_timer = nullptr; }
    release_art();
    if (!settings_art_in_use()) settings_sprite_release();
    if (s_screen) { lv_obj_del(s_screen); s_screen = nullptr; }
    s_title = s_code = s_addr = s_join = s_pic = s_hint = nullptr;
    for (lv_obj_t *&d : s_dots) d = nullptr;
    s_shown = SHOWN_NONE;
    s_stepDrawn = -1;
}

void onEnter() {
    if (!s_screen) return;
#ifndef ARDUINO
    // Simulator only: ORB_PHONE_AFTER_SETUP=1 shows the "Connected!" pause, so --themeshot
    // can photograph it.
    if (getenv("ORB_PHONE_AFTER_SETUP")) s_pauseNext = true;
    // ORB_PHONE_GUIDE=<0..4> shows the Home Screen guide at that step, for --themeshot.
    if (const char *g = getenv("ORB_PHONE_GUIDE")) {
        s_guide = true;
        s_step = atoi(g) % 5;
        s_guideStart = s_stepAt = lv_tick_get();
    }
#endif
    if (s_pauseNext) { s_pauseNext = false; s_pauseUntil = lv_tick_get() + AFTER_SETUP_PAUSE_MS; }
    if (!s_setup) attach_art();   // the setup page is plain black and covers the screen
    if (s_guide && !s_setup) app_shell::setCaptured(true);   // the knob steps through the guide
    s_stepDrawn = -1;
    refresh();
}

// A turn while the guide shows: the next or previous tap. It stops at the first and the
// last (no wrapping round: "Last step" means last).
void onTurn(int delta) {
    if (!s_guide || s_step == GUIDE_ALL_SET || !delta) return;
    s_step = delta > 0 ? (s_step < 3 ? s_step + 1 : 3) : (s_step > 0 ? s_step - 1 : 0);
    s_stepAt = lv_tick_get();
    refresh();
}

// Settings > Phone app. Deferred: this is called from inside Settings' own press handler,
// and switching screens there could free Settings under it.
void openFromSettings() {
    s_fromSettings = true;
    s_setup = false;
    lv_async_call([](void *) { app_shell::selectApp(app_shell::APP_PHONE); }, nullptr);
}

// A press leaves: back to Settings if that is where it was opened, otherwise (the first time
// after setup) on to the screen the Orb starts on.
void openSetup() {
    s_setup = true;
    s_fromSettings = false;
    lv_async_call([](void *) {
        app_shell::selectApp(app_shell::APP_PHONE);
        app_shell::setCaptured(true);   // turning the knob must not wander off setup
        refresh();                      // already on this screen: onEnter did not run
    }, nullptr);
}

void onPress() {
    if (s_guide && !s_setup) {
        // A press stops the guide, and it stops coming back by itself: Settings > Phone app
        // and a fresh scan still bring it.
        set_no_guide();
        end_guide(true);
        return;
    }
    s_codeScanned = false;
    if (s_setup) {
        // To the knob's choice, "Choose a network here" selected. Its "Use my phone instead"
        // comes back here through openSetup().
        s_setup = false;
        lv_async_call([](void *) {
            app_shell::selectApp(app_shell::APP_SETTINGS);
            app_shell::setCaptured(true);
            settingsview::openWifiSetupPrompt();
        }, nullptr);
        return;
    }
    leave();
}

}  // namespace phone_qr

namespace {
// Off the Phone screen: back to Settings if that is where it was opened, otherwise (the
// first time after setup, or a guide that came up by itself) on to the start screen.
void leave() {
    int to = app_shell::APP_SETTINGS;
    if (!s_fromSettings) {
        to = app_shell::APP_CLOCK;
#ifdef ARDUINO
        if (const int start = phone_page::startScreen(); start > 0) to = start;
#endif
    }
    s_fromSettings = false;
    lv_async_call([](void *p) { app_shell::selectApp((int)(intptr_t)p); }, (void *)(intptr_t)to);
}
}  // namespace

namespace phone_qr {

// The code's job is done, but where to go depends on the phone: in Safari, the guide
// (phoneReport); already a Home Screen app, away. It used to leave at once (Kevin,
// 2026-12-02: the app was open and the Orb was still showing the code).
void phoneOpened() {
    if (!s_screen || s_setup || s_guide || app_shell::index() != app_shell::APP_PHONE) return;
    s_codeScanned = true;
    s_scannedAt = lv_tick_get();
}

void phoneReport(bool inApp) {
    const bool scanned = s_codeScanned && app_shell::index() == app_shell::APP_PHONE;
    s_codeScanned = false;
    if (inApp) {
        set_no_guide();
        if (s_guide && app_shell::index() == app_shell::APP_PHONE) {
            s_step = GUIDE_ALL_SET;
            s_stepAt = lv_tick_get();
            app_shell::setCaptured(false);
            refresh();
        } else if (s_guide) {
            s_guide = false;
        } else if (scanned) {
            leave();
        }
        return;
    }
    if (s_guide) return;                 // already showing: it keeps its place
    if (!scanned) {
        // Not straight after a scan: by itself, only until the app is on a Home Screen, and
        // never over setup, a ringing alarm or a ringing timer.
        if (no_guide() || s_setup || orb_alarm::ringing() || orb_timer::ringing()) return;
        s_fromSettings = false;
    }
    start_guide();
}

void onExit() {
    s_pauseUntil = 0;   // coming back from the menu later shows the code straight away
    s_codeScanned = false;
    if (s_guide) { s_guide = false; s_stepDrawn = -1; }   // left some other way: the guide is over
    if (!s_screen) return;
    release_art();
    // The next screen takes the art again if it wears it; the ringing panel may be using it now.
    if (!orb_alarm::ringing()) settings_sprite_release();
}

#ifdef ARDUINO
// Its own namespace, not Zion's "capsuleradar", like the alarm's.
static constexpr const char *NVS_NS = "orbphone";

void rememberToShow() {
    Preferences p;
    if (p.begin(NVS_NS, false)) {
        if (!p.getBool("show", false)) p.putBool("show", true);
        p.end();
    }
}

bool takeRemembered() {
    Preferences p;
    if (!p.begin(NVS_NS, false)) return false;
    const bool show = p.getBool("show", false);
    if (show) p.putBool("show", false);
    p.end();
    s_pauseNext = show;
    return show;
}
#else
void rememberToShow() {}
bool takeRemembered() { return false; }
#endif

}  // namespace phone_qr

namespace {
#ifdef ARDUINO
bool no_guide() {
    if (s_noGuide < 0) {
        Preferences p;
        s_noGuide = 0;
        if (p.begin("orbphone", true)) { s_noGuide = p.getBool("noguide", false) ? 1 : 0; p.end(); }
    }
    return s_noGuide == 1;
}
void set_no_guide() {
    if (no_guide()) return;
    s_noGuide = 1;
    Preferences p;
    if (p.begin("orbphone", false)) { p.putBool("noguide", true); p.end(); }
}
#else
bool no_guide() { return s_noGuide == 1; }
void set_no_guide() { s_noGuide = 1; }
#endif
}  // namespace

namespace phone_qr {

}  // namespace phone_qr
