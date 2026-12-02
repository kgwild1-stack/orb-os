#pragma once
// QR codes for people who have never set up a gadget. Part of this fork, not Zion's
// firmware: see OUR-NOTES.md.
//
// Two codes, both read by the ordinary iPhone camera, no app needed:
//
//   - JOIN: on the first-boot "Use my phone instead" page. Scanning it offers to join
//     "The Orb Setup", and once joined the phone opens the Wi-Fi setup page by itself.
//     Nobody has to find the network in Settings or spell its name.
//   - CONTROL: on the Phone screen in the knob menu. Scanning it opens the Orb's own page
//     (theorb.local) in Safari, which they can then add to their Home Screen.
//
// The Phone screen also opens by itself once, the first time the Orb comes up on a new
// network after setup, so the second step follows the first without anyone looking for it.
// That time it says "Connected!" for fifteen seconds before the code appears, because the
// phone that did the setup is still finding its way back to home WiFi.
//
// Called from Zion's code in a few lines:
//   - settings_view.cpp builds the first-boot phone page with buildJoinPage();
//   - main.cpp and sim_main.cpp register the Phone screen (app_shell::APP_PHONE);
//   - main.cpp calls rememberToShow() when the Orb needs setup, and takeRemembered() on a
//     connected boot to decide whether to open the Phone screen.
#include <lvgl.h>

namespace phone_qr {

// The text the JOIN code carries: the standard Wi-Fi QR format for an open network.
extern const char *const JOIN_TEXT;
// The text the CONTROL code carries: the Orb's page on the home network.
extern const char *const CONTROL_URL;

// A scannable code: dark modules on a white card with the quiet border scanners need.
// `size` is the card's outer width and height in pixels.
lv_obj_t *addCode(lv_obj_t *parent, const char *text, int size);

// Fills the first-boot phone page (an empty, opaque, full-screen object) with the join
// code, one line of instruction, the network name for anyone who would rather type it,
// and Back.
void buildJoinPage(lv_obj_t *page);

// The Phone screen, for app_shell::addLazy. It wears the Settings screen's themed
// background, glass, typefaces and colours, like the Alarm screen.
lv_obj_t *build();
void destroy();
void onEnter();
void onExit();

// Show the Phone screen once, on the next boot that reaches the home network. Kept in NVS
// so it survives the reboot that ends setup.
void rememberToShow();
// True once after rememberToShow(), and clears it. Also arms the "Connected!" pause for
// the Phone screen's next entry.
bool takeRemembered();

}  // namespace phone_qr
