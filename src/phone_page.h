#pragma once
// The phone app: the page at http://theorb.local/ and the small JSON API behind it. Part of
// this fork, not Zion's firmware: see OUR-NOTES.md.
//
// The page itself is web/phone/index.html, gzipped into phone_page_data.h by
// tools/build_phone_page.sh. Edit the HTML, run the script, rebuild.
//
// Everything it changes goes through the same host_* functions the knob's Settings screen
// uses, so the phone and the knob can never disagree about what a setting means or where it
// is saved. Handlers run from loop(), on the same thread as LVGL and the SD card, like every
// other route on Zion's web server.
//
// Called from main.cpp in one line, before Zion's own routes: phone_page::begin(g_web).
// Zion's old front page moves to /about, and his configuration form stays at /legacy.
#ifdef ARDUINO
#include <WebServer.h>

namespace phone_page {

void begin(WebServer &web);

// The screen chosen on the phone to start on, as an index for app_shell::selectApp(), or -1
// to stay on the Clock. main.cpp calls it once at boot, when nothing else (setup, a missing
// card, the first Phone screen) has claimed the start.
int startScreen();

}  // namespace phone_page
#endif
