#pragma once
// This fork (gift-v2, 2026-12-07): the winding screen built from the look the Orb is wearing.
//
// Only Steam Punk and Steam Punk Animated ship winding art (wind_bg.png, wind_crank.png).
// Every other look used to get a black screen with a ring and three lines of words. Kevin
// asked for every screen of a look to match its clock face, with no new artwork, so a look
// without winding art now gets one made from what it already has:
//
//   background  the look's own clock face (clock_plate.png, with its glass on top), dimmed
//               so the words stay readable over it
//   crank       the look's own MINUTE hand (and its shadow), turning about its own pivot at
//               the dial's centre, one sweep per turn of the knob: "cranking the hands"
//
// Nothing here is decoded from the card: the clock is the screen underneath, so its face,
// glass and hands are already in memory. The only cost is one dimmed copy of the face,
// 424 KB of PSRAM, taken when the winding screen opens and handed back when it closes.
// If that allocation fails the screen falls back to the look's plain winding colour, which
// is what every look showed before this.
#include <lvgl.h>
#include "custom_sprite.h"

namespace wind_look {

// The dimmed face, ready for lv_img_set_src, or nullptr when the look has no clock face
// (or memory ran short). Built on the first call after release().
const lv_img_dsc_t *background();

// The crank: the look's minute hand. False when the look has no minute hand art.
// pivotX/Y are inside the sprite, centreX/Y are on the screen (the dial's hub).
struct Crank {
    CustomSprite sprite;
    CustomSprite shadow;      // {nullptr} when the look casts no hand shadows
    int pivotX, pivotY;
    int centreX, centreY;
    int shadowDX, shadowDY;
};
bool crank(Crank &out);

// Give the dimmed face back. Called when the winding screen closes.
void release();

}  // namespace wind_look
