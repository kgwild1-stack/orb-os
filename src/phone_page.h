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

// The Flight Tracker's settings, as the phone shows them. Filled by host_flight_get() in
// main.cpp, which owns the variables; changes go through Zion's own routes (/units, /trail,
// /milonly and so on, which take v= and save=1), so nothing about them is written twice.
struct Flight {
    int   units;        // 0 aviation (nm, ft, kt), 1 metric, 2 imperial
    float rangeKm;
    int   alertMode;    // 0 off, 1 emergencies, 2 new aircraft too
    int   minAltFt;
    bool  milOnly, airports, hideGround, sweep;
    int   trail;        // 0 off .. 3 long
    int   maxAc, maxAcLimit;
};

}  // namespace phone_page
#endif
