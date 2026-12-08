// This fork: drop shadows under the words. See text_lift.h.
#include "text_lift.h"

#include "theme_style.h"

namespace {

// How dark the shadow is at its heart, of black, for light words (dark ink gets about a third
// of it; see for_each_tap). Dark enough to lift cream words off a dimmed painting.
constexpr int STRENGTH = 235;

// Draw the label's own text again, offset, in black: what lv_label's draw_main does, with
// the colour and position changed. Done in DRAW_MAIN_BEGIN, so it lands under the label.
void draw_shadow(lv_event_t *e) {
    lv_obj_t *obj = lv_event_get_target(e);
    lv_label_t *label = (lv_label_t *)obj;
    if (!label->text || !label->text[0]) return;
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);

    lv_area_t txt;
    lv_obj_get_content_coords(obj, &txt);

    lv_text_flag_t flag = LV_TEXT_FLAG_NONE;
    if (label->recolor) flag |= LV_TEXT_FLAG_RECOLOR;
    if (label->expand) flag |= LV_TEXT_FLAG_EXPAND;
    if (lv_obj_get_style_width(obj, LV_PART_MAIN) == LV_SIZE_CONTENT && !obj->w_layout) flag |= LV_TEXT_FLAG_FIT;

    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.ofs_x = label->offset.x;
    d.ofs_y = label->offset.y;
    d.flag = flag;
    lv_obj_init_draw_label_dsc(obj, LV_PART_MAIN, &d);
    if (d.opa <= LV_OPA_MIN) return;
    const lv_opa_t textOpa = d.opa;
    const int textLuma = text_lift::luma_of(d.color);
    d.color = lv_color_black();
    d.flag &= ~LV_TEXT_FLAG_RECOLOR;   // the shadow is one colour whatever the text asks for
    d.decor = LV_TEXT_DECOR_NONE;

    // A label drawn enlarged (the Weather screen's big temperature is zoomed up to 3x) is
    // drawn at its own size and then scaled, shadow and all, so its offset is divided back
    // down here or the shadow lands a whole letter away and reads as a second word.
    const int zoom = LV_MAX(64, (int)lv_obj_get_style_transform_zoom(obj, LV_PART_MAIN));
    const lv_area_t *clip0 = ctx->clip_area;
    text_lift::for_each_tap([&](int dx, int dy, lv_opa_t opa) {
        lv_area_t at = txt;
        lv_area_move(&at, (lv_coord_t)(dx * 256 / zoom), (lv_coord_t)(dy * 256 / zoom));
        lv_area_t clip;
        if (!_lv_area_intersect(&clip, &at, clip0)) return;
        ctx->clip_area = &clip;
        d.opa = (lv_opa_t)((int)opa * textOpa / 255);
        lv_draw_label(ctx, &d, &at, label->text, nullptr);
    }, textLuma);
    ctx->clip_area = clip0;
}

// The label must be redrawn over the area its shadow reaches, not just its own box.
void grow(lv_event_t *e) {
    int dx, dy;
    text_lift::offset(dx, dy);
    lv_coord_t *s = (lv_coord_t *)lv_event_get_param(e);
    const lv_coord_t need = (lv_coord_t)(LV_MAX(LV_ABS(dx), LV_ABS(dy)) + 3);
    if (*s < need) *s = need;
}

void on_event(lv_event_t *e) {
    const lv_event_code_t c = lv_event_get_code(e);
    if (c == LV_EVENT_DRAW_MAIN_BEGIN) draw_shadow(e);
    else if (c == LV_EVENT_REFR_EXT_DRAW_SIZE) grow(e);
}

}  // namespace

void text_lift::offset(int &dx, int &dy) {
    // The clock's own light, at half the throw: words sit lower on the dial than hands.
    const theme_style::Clock &c = theme_style::clock();
    if (c.shadowOn && (c.shadowDX || c.shadowDY)) {
        dx = c.shadowDX / 2;
        dy = c.shadowDY / 2;
        // At least two pixels of throw, at most three: less is a smudge, more is a double.
        const int m = LV_MAX(LV_ABS(dx), LV_ABS(dy));
        if (m < 2) { dx = dx * 2 / LV_MAX(1, m); dy = dy * 2 / LV_MAX(1, m); if (!dx && !dy) dy = 2; }
        dx = LV_CLAMP(-3, dx, 3);
        dy = LV_CLAMP(-3, dy, 3);
    } else {
        dx = 1;
        dy = 2;
    }
}

lv_opa_t text_lift::strength() { return (lv_opa_t)STRENGTH; }

void text_lift::apply(lv_obj_t *label) {
    if (!label) return;
    // Once only: a second callback would draw the shadow twice as dark.
    lv_obj_remove_event_cb(label, on_event);
    lv_obj_add_event_cb(label, on_event, LV_EVENT_ALL, nullptr);
    lv_obj_refresh_ext_draw_size(label);
}
