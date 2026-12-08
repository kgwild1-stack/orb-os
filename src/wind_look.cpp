// This fork: the winding screen made from the worn look. See wind_look.h.
#include "wind_look.h"

#include "config.h"        // SCREEN_W / SCREEN_H
#include "theme_style.h"   // the look's hand pivots and shadow offset
#include <stdlib.h>
#include <string.h>
#ifdef ARDUINO
#include <Arduino.h>
#include <esp_heap_caps.h>
#else
#include <stdio.h>
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
static void *heap_caps_malloc(size_t n, int) { return malloc(n); }
static void heap_caps_free(void *p) { free(p); }
#endif

namespace {

// How much of the face shows through: 0 black, 255 untouched. Dark enough that the look's
// white and grey winding words read over the busiest face in the gift set (Steampunk
// Knight's painting) and light enough that the face is still plainly the face.
constexpr uint8_t FACE_BRIGHTNESS = 140;

uint16_t    *s_buf = nullptr;
lv_img_dsc_t s_dsc = {};
uint8_t     *s_hand = nullptr;   // the minute hand, re-expressed for an ordinary blend

// A hand the clock MULTIPLIES onto its face (ink on a white card: Clock 1, End Days, Silly
// Walks) or SCREENS onto it (a glow on a black card: Le Roi Soleil), turned into one that
// is simply laid on top, so LVGL can rotate it like any crank.
//
// Multiply by s is the same as laying black over the face at opacity 1 - s, so the card's
// white becomes clear and the ink stays ink. Screen by s is the same as laying the hand's
// own colour, brightened, at opacity s, so the card's black becomes clear and the glow
// keeps its colour. Exact for grey hands, very close for tinted ones, and it avoids the
// 565 rounding that left a faint box round a multiplied hand.
CustomSprite as_plain(const CustomSprite &src, int blend) {
    const size_t n = (size_t)src.w * src.h;
    if (!s_hand) s_hand = (uint8_t *)heap_caps_malloc(n * 3, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_hand) return { nullptr, 0, 0 };
    for (size_t i = 0; i < n; ++i) {
        lv_color_t c;
        c.full = (uint16_t)(src.data[i * 3] | (src.data[i * 3 + 1] << 8));
        const uint32_t c32 = lv_color_to32(c);
        const int r = (c32 >> 16) & 0xFF, g = (c32 >> 8) & 0xFF, b = c32 & 0xFF;
        const int a0 = src.data[i * 3 + 2];
        int hi = r > g ? r : g; if (b > hi) hi = b;
        int a;
        lv_color_t out;
        if (blend == 1) {
            a = 255 - hi;
            out = lv_color_black();
        } else {
            a = hi;
            out = a ? lv_color_make((uint8_t)(r * 255 / a), (uint8_t)(g * 255 / a), (uint8_t)(b * 255 / a))
                    : lv_color_black();
        }
        s_hand[i * 3]     = (uint8_t)(out.full & 0xFF);
        s_hand[i * 3 + 1] = (uint8_t)(out.full >> 8);
        s_hand[i * 3 + 2] = (uint8_t)(a * a0 / 255);
    }
    return { s_hand, src.w, src.h };
}

}  // namespace

const lv_img_dsc_t *wind_look::background() {
    if (s_buf) return &s_dsc;
    const uint16_t *plate = custom_plate();
    if (!plate) return nullptr;
    const size_t px = (size_t)SCREEN_W * SCREEN_H;
    s_buf = (uint16_t *)heap_caps_malloc(px * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_buf) {
#ifdef ARDUINO
        Serial.println("[wind] no room for the dimmed face; plain winding screen instead");
#endif
        return nullptr;
    }
    // The clock's glass goes on first, so the winding screen has the same reflections as the
    // face, then everything is dimmed together. Under the crank rather than over it: glass
    // over a hand that redraws on every detent would mean blending a full-screen layer on
    // every frame, which is the cost the winding screen was rebuilt to avoid.
    const uint8_t *glass = custom_overlay();   // lo, hi, alpha per pixel; nullptr if none
    const lv_color_t black = lv_color_black();
    for (size_t i = 0; i < px; ++i) s_buf[i] = plate[i];
    // A "hand" the size of the whole dial is really the face: The Watcher's eyeball is its
    // second hand, turning on a plain red plate. It goes in at rest, under the glass.
    const theme_style::Clock &cs = theme_style::clock();
    for (int k = 0; k < 3; ++k) {
        if (!cs.hand[k].show) continue;
        const CustomSprite h = custom_hand(k);
        if (!h.data || h.w < SCREEN_W * 85 / 100 || h.h < SCREEN_H * 85 / 100) continue;
        // ...and mostly ink. Size alone is not enough: Aviator's minute hand ships on a
        // canvas nearly the size of the dial, a thin hand on clear pixels, and it is the crank.
        {
            size_t inked = 0;
            const size_t n = (size_t)h.w * h.h;
            for (size_t i = 0; i < n; ++i) if (h.data[i * 3 + 2] > 16) ++inked;
            if (inked * 10 < n * 4) continue;
        }
        const int ox = cs.hand[k].centerX - cs.hand[k].pivotX;
        const int oy = cs.hand[k].centerY - cs.hand[k].pivotY;
        for (int y = 0; y < h.h; ++y) {
            const int sy = y + oy;
            if (sy < 0 || sy >= SCREEN_H) continue;
            for (int x = 0; x < h.w; ++x) {
                const int sx = x + ox;
                if (sx < 0 || sx >= SCREEN_W) continue;
                const uint8_t *q = h.data + ((size_t)y * h.w + x) * 3;
                if (!q[2]) continue;
                lv_color_t hc, d;
                hc.full = (uint16_t)(q[0] | (q[1] << 8));
                d.full = s_buf[(size_t)sy * SCREEN_W + sx];
                s_buf[(size_t)sy * SCREEN_W + sx] = lv_color_mix(hc, d, q[2]).full;
            }
        }
    }
    for (size_t i = 0; i < px; ++i) {
        lv_color_t c;
        c.full = s_buf[i];
        if (glass) {
            const uint8_t a = glass[i * 3 + 2];
            if (a) {
                lv_color_t g;
                g.full = (uint16_t)(glass[i * 3] | (glass[i * 3 + 1] << 8));
                c = lv_color_mix(g, c, a);
            }
        }
        s_buf[i] = lv_color_mix(c, black, FACE_BRIGHTNESS).full;
    }
    s_dsc.header.always_zero = 0;
    s_dsc.header.w = SCREEN_W;
    s_dsc.header.h = SCREEN_H;
    s_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
    s_dsc.data_size = (uint32_t)(px * 2);
    s_dsc.data = (const uint8_t *)s_buf;
    return &s_dsc;
}

bool wind_look::crank(Crank &out) {
    const theme_style::Clock &c = theme_style::clock();
    const theme_style::Hand &m = c.hand[1];
    if (!m.show) return false;
    out.sprite = custom_hand(1);
    if (!out.sprite.data) return false;
    out.shadow = c.shadowOn ? custom_shadow(1) : CustomSprite{ nullptr, 0, 0 };
    out.pivotX = m.pivotX;
    out.pivotY = m.pivotY;
    out.centreX = m.centerX;
    out.centreY = m.centerY;
    out.shadowDX = c.shadowDX;
    out.shadowDY = c.shadowDY;
    if (m.blend == 1 || m.blend == 2) {
        if (CustomSprite conv = as_plain(out.sprite, m.blend); conv.data) out.sprite = conv;
    }
    return true;
}

void wind_look::release() {
    if (s_buf) heap_caps_free(s_buf);
    s_buf = nullptr;
    if (s_hand) heap_caps_free(s_hand);
    s_hand = nullptr;
    s_dsc = {};
}
