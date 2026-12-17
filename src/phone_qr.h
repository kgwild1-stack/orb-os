#pragma once
// QR codes for people who have never set up a gadget. Part of this fork, not Zion's
// firmware: see OUR-NOTES.md.
//
// Two codes, both read by the ordinary iPhone camera, no app needed:
//
//   - JOIN: on the first-boot "Use my phone instead" page. Scanning it offers to join
//     "The Orb Setup", and once joined the phone opens the Wi-Fi setup page by itself.
//     Nobody has to find the network in Settings or spell its name.
//   - CONTROL: on the Phone screen, opened from Settings > Phone app. Scanning it opens the Orb's own page in
//     Safari, by the Orb's address rather than theorb.local (mesh Wi-Fi drops .local lookups),
//     so the Home Screen icon they add from it keeps working.
//
// The Phone screen also opens by itself once, the first time the Orb comes up on a new
// network after setup, so the second step follows the first without anyone looking for it.
// That time it says "Connected!" for fifteen seconds before the code appears, because the
// phone that did the setup is still finding its way back to home WiFi.
//
// Called from Zion's code in a few lines:
//   - settings_view.cpp builds the first-boot phone page with buildJoinPage(), shows it first
//     after a reset, and opens the Phone screen from its Phone app row (openFromSettings());
//   - main.cpp and sim_main.cpp register the Phone screen (app_shell::APP_PHONE), hidden from
//     the knob's rotation;
//   - main.cpp calls rememberToShow() when the Orb needs setup, and takeRemembered() on a
//     connected boot to decide whether to open the Phone screen.
#include <lvgl.h>

namespace phone_qr {

// The text the JOIN code carries: the standard Wi-Fi QR format for an open network.
extern const char *const JOIN_TEXT;
// The CONTROL code's text before the Orb has an address (and always in the simulator). On a
// connected Orb the code carries http://<its address>/ instead: see control_url() in the .cpp.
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
// The knob's press on the Phone screen: back to Settings, or on to the start screen.
void onPress();
// Settings > Phone app.
void openFromSettings();
// The setup code (the JOIN page), on the Phone screen with the knob captured: after a reset,
// after the no-SD-card notice, and from "Use my phone instead". Never inside Settings: the
// phone's setup page is served by the Orb while this shows, and Settings holds so much
// internal RAM that with it on screen the Orb had 2.4 KB left and could not answer the phone
// (found 2026-12-02). A press goes to the knob's choice in Settings. Deferred, so it is safe
// from inside Settings' own press handler.
void openSetup();
// A phone just loaded the phone app (phone_page.cpp, GET /). If the control code is on
// screen its job is done. The phone's report (phoneReport, below) says what comes next: the
// Home Screen guide for Safari, or on as a press would (to the start screen after setup,
// back to Settings when opened from there) for a Home Screen app. A phone that does not
// report within 6 seconds gets the press. Kevin, 2026-12-02: the app was open and the Orb
// was still showing the code. Nothing happens on any other screen, or while the setup code
// shows.
void phoneOpened();

// The phone app says where it is running, once each time it loads (POST /api/homeguide):
// in Safari (inApp false) or opened from a Home Screen icon (inApp true).
//   - In Safari straight after its code was scanned: the Home Screen guide, a picture of
//     each of the four taps in Safari, since Safari's menus cover the phone's own guide.
//   - In Safari at any other time: the same, by itself, from whatever screen is up, until the
//     app has been opened from a Home Screen or a press has stopped the guide once (kept in
//     NVS; a reset clears it). Never over setup, or a ringing alarm or timer.
//   - From a Home Screen: "All set!" if the guide is showing, then on as a press would.
// The guide stays on each tap until the knob turns ("Turn the knob for the next step"; gift7,
// after Kevin found 6-second steps too fast to follow); a press ends it; 10 minutes without a
// turn ends it by itself. Kevin, 2026-12-16, after a real setup got lost at the Home Screen step.
void phoneReport(bool inApp);
// A knob turn on the Phone screen (only delivered while the guide holds the knob).
void onTurn(int delta);

// Show the Phone screen once, on the next boot that reaches the home network. Kept in NVS
// so it survives the reboot that ends setup.
void rememberToShow();
// True once after rememberToShow(), and clears it. Also arms the "Connected!" pause for
// the Phone screen's next entry.
bool takeRemembered();

}  // namespace phone_qr
