/*
  arena_draw.cpp — paddles, balls and rings for the games that are drawn by
  hand on the round screen. Angles are screen angles (0 = right, clockwise),
  ball positions are pixels from the centre.
*/

#include "ui_internal.h"

#include <math.h>

namespace {
constexpr int CENTER = 120;
constexpr float RAD = 0.017453292519943295f;
lv_point_t origin = { CENTER, CENTER };   // where the panel's middle is being drawn

float wrap360(float a) {
  a = fmodf(a, 360.0f);
  return a < 0 ? a + 360.0f : a;
}

void invalidate(lv_obj_t* obj, int x1, int y1, int x2, int y2) {
  lv_area_t c;
  lv_obj_get_coords(obj, &c);
  lv_area_t a = { c.x1 + x1, c.y1 + y1, c.x1 + x2, c.y1 + y2 };
  lv_obj_invalidate_area(obj, &a);
}
}  // namespace

lv_obj_t* uiArena(lv_obj_t* parent, lv_event_cb_t draw) {
  lv_obj_t* o = uiBox(parent, 240, 240);
  lv_obj_set_pos(o, 0, 0);
  lv_obj_set_clickable(o, false);
  lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

// The screen slides in and out, so the middle is not always at (120, 120).
lv_layer_t* uiArenaLayer(lv_event_t* e) {
  lv_area_t c;
  lv_obj_get_coords(lv_event_get_target_obj(e), &c);
  origin = { c.x1 + CENTER, c.y1 + CENTER };
  return lv_event_get_layer(e);
}

void uiArenaArc(lv_layer_t* layer, float from, float to, int radius, int width,
                lv_color_t color, lv_opa_t opa) {
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.center = { origin.x, origin.y };
  d.radius = static_cast<uint16_t>(radius);
  d.width = width;
  if (to - from >= 359.0f) {
    d.start_angle = 0;
    d.end_angle = 360;
  } else {
    d.start_angle = wrap360(from);
    d.end_angle = wrap360(to);
    d.rounded = 1;
  }
  d.color = color;
  d.opa = opa;
  lv_draw_arc(layer, &d);
}

void uiArenaBall(lv_layer_t* layer, float x, float y, int r) {
  const int cx = origin.x + static_cast<int>(lroundf(x)), cy = origin.y + static_cast<int>(lroundf(y));
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.color = UI_COL_REWARD;
  d.opa = LV_OPA_COVER;
  lv_area_t outer = { cx - r, cy - r, cx + r - 1, cy + r - 1 };
  lv_draw_fill(layer, &d, &outer);
  d.color = UI_COL_CLOUD;
  lv_area_t inner = { cx - r + 3, cy - r + 3, cx + r - 4, cy + r - 4 };
  lv_draw_fill(layer, &d, &inner);
}

void uiArenaTouchBall(lv_obj_t* arena, float x, float y, int r) {
  const int cx = CENTER + static_cast<int>(lroundf(x)), cy = CENTER + static_cast<int>(lroundf(y));
  invalidate(arena, cx - r - 2, cy - r - 2, cx + r + 2, cy + r + 2);
}

void uiArenaTouchArc(lv_obj_t* arena, float angle, float half, int radius, int width) {
  int x1 = 240, y1 = 240, x2 = 0, y2 = 0;
  for (int i = 0; i <= 8; i++) {
    const float a = (angle - half + half * i / 4.0f) * RAD;
    for (int r : { radius, radius - width }) {
      const int x = CENTER + static_cast<int>(lroundf(cosf(a) * r));
      const int y = CENTER + static_cast<int>(lroundf(sinf(a) * r));
      if (x < x1) x1 = x;
      if (y < y1) y1 = y;
      if (x > x2) x2 = x;
      if (y > y2) y2 = y;
    }
  }
  invalidate(arena, x1 - width, y1 - width, x2 + width, y2 + width);
}
