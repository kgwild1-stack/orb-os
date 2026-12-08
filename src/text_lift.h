#pragma once
// This fork (gift-v2, 2026-12-08): words that stand up off the dial.
//
// Kevin asked for the words on the Weather, Alarm, Timer and Settings screens to look lifted
// off the background, with a drop shadow, "to give it more of a 3D look". LVGL 8 has no text
// shadow, so this draws one: just before a label draws itself, the same text is drawn a few
// pixels down and to the side, in a soft dark copy, from the SAME light the clock's hands
// cast their shadows by (theme_style::clock().shadowDX/DY), so a look's words and hands agree
// on where the light is. A look whose hands cast no shadow gets light from the upper left.
//
// One call per label, at creation; the shadow then follows the label's text, font, colour,
// opacity, zoom and position by itself, because it is drawn from the label at draw time
// rather than kept as a second label that would have to be kept in step.
#include <lvgl.h>

namespace text_lift {

// Give this label a drop shadow. Safe to call more than once on the same label.
void apply(lv_obj_t *label);

// The offset and strength in use for the worn look (pixels, and 0..255 of black at the
// shadow's heart). For other drawing code that wants the same shadow (Settings' canvas).
void offset(int &dx, int &dy);
lv_opa_t strength();

// The same shadow for code that draws glyphs itself: calls draw(dx, dy, opa) for each tap
// of the soft shadow. Settings' canvas renderer uses this. `textLuma` (0..255) is how light
// the words are: light words on a dark dial need a deep shadow to show at all, dark ink on
// a light dial needs only a faint one, or it reads as the same word printed twice.
//
// Five taps a pixel apart round the offset, so the shadow's edge is soft rather than a
// second, sharp copy of the word.
template <typename F> void for_each_tap(F draw, int textLuma = 255) {
    int dx, dy;
    offset(dx, dy);
    const int a = strength() * (90 + 165 * textLuma / 255) / 255;   // 35% (black ink) .. 100%
    const lv_opa_t core = (lv_opa_t)(a * 40 / 100), edge = (lv_opa_t)(a * 16 / 100);
    draw(dx, dy, core);
    draw(dx + 1, dy, edge);
    draw(dx - 1, dy, edge);
    draw(dx, dy + 1, edge);
    draw(dx, dy - 1, edge);
}

// How light a colour is, 0..255, for the above.
inline int luma_of(lv_color_t c) {
    const uint32_t v = lv_color_to32(c);
    return (int)((((v >> 16) & 0xFF) * 3 + ((v >> 8) & 0xFF) * 6 + (v & 0xFF)) / 10);
}

}  // namespace text_lift
