/*
  theme.cpp — see theme.h. One implementation of the look, so every screen,
  toast and dialog stays consistent.
*/

#include "ui_internal.h"

// --- scenes --------------------------------------------------------------------

namespace {

constexpr uint32_t DRIFT_MS = 250;
constexpr uint32_t CHASE_MS = 110;
constexpr uint32_t HINT_MS = 3200;

struct SceneState {
  sky::Scene kind;
  UiDots side = UiDots::Right;
  uint8_t dots = 0, current = 0;
  bool fill = false, chase = false;
  uint8_t chaseAt = 0;
  lv_obj_t* pet = nullptr;
  lv_obj_t* hint = nullptr;
  char hintText[2][28] = {};
  uint8_t hintShown = 0;
  uint32_t hintAt = 0;
};

uint32_t driftAt = 0, chaseAt = 0;
bool buddiesBlink = false;
constexpr lv_obj_flag_t BUDDY_FLAG = LV_OBJ_FLAG_USER_1;
lv_image_dsc_t skyImage;

SceneState* stateOf(lv_obj_t* scr) {
  return scr ? static_cast<SceneState*>(lv_obj_get_user_data(scr)) : nullptr;
}

lv_area_t coordsOf(lv_obj_t* obj) {
  lv_area_t a;
  lv_obj_get_coords(obj, &a);
  return a;
}

struct DrawCtx { lv_layer_t* layer; int32_t x, y; };

void drawRect(void* ctx, const sky::Rect& r) {
  DrawCtx* d = static_cast<DrawCtx*>(ctx);
  lv_area_t a = { d->x + r.x, d->y + r.y, d->x + r.x + r.w - 1, d->y + r.y + r.h - 1 };
  const lv_area_t& clip = d->layer->_clip_area;
  if (a.x2 < clip.x1 || a.x1 > clip.x2 || a.y2 < clip.y1 || a.y1 > clip.y2) return;
  lv_draw_fill_dsc_t dsc;
  lv_draw_fill_dsc_init(&dsc);
  dsc.color = lv_color_hex(r.rgb);
  lv_draw_fill(d->layer, &dsc, &a);
}

void invalidateRect(void* ctx, const sky::Rect& r) {
  lv_obj_t* scr = static_cast<lv_obj_t*>(ctx);
  lv_area_t c = coordsOf(scr);
  lv_area_t a = { c.x1 + r.x, c.y1 + r.y, c.x1 + r.x + r.w - 1, c.y1 + r.y + r.h - 1 };
  lv_obj_invalidate_area(scr, &a);
}

// Center of dot i. The spacing shrinks so long lists stay on the visible rim.
void dotCenter(const SceneState& s, uint8_t i, int32_t& x, int32_t& y) {
  float range = s.side == UiDots::Right ? 80.0f : 68.0f;
  float step = s.dots > 1 ? range / (s.dots - 1) : 0.0f;
  if (step > 9.0f) step = 9.0f;
  float deg = (s.side == UiDots::Right ? 0.0f : -90.0f) + (i - (s.dots - 1) / 2.0f) * step;
  x = static_cast<int32_t>(lroundf(120.0f + 111.0f * cosf(deg * static_cast<float>(DEG_TO_RAD))));
  y = static_cast<int32_t>(lroundf(120.0f + 111.0f * sinf(deg * static_cast<float>(DEG_TO_RAD))));
}

void invalidateDots(lv_obj_t* scr, const SceneState& s) {
  for (uint8_t i = 0; i < s.dots; i++) {
    int32_t x, y;
    dotCenter(s, i, x, y);
    invalidateRect(scr, { static_cast<int16_t>(x - 5), static_cast<int16_t>(y - 5), 10, 10, 0 });
  }
}

void sceneDraw(lv_event_t* e) {
  lv_obj_t* scr = lv_event_get_target_obj(e);
  SceneState* s = stateOf(scr);
  if (!s) return;
  lv_area_t c = coordsOf(scr);
  DrawCtx d = { lv_event_get_layer(e), c.x1, c.y1 };
  sky::eachRect(s->kind, drawRect, &d);

  for (uint8_t i = 0; i < s->dots; i++) {
    int32_t x, y;
    dotCenter(*s, i, x, y);
    bool lit = s->chase ? (i == s->chaseAt) : (s->fill ? i <= s->current : i == s->current);
    int32_t half = (s->chase ? lit : i == s->current) ? 4 : 2;
    lv_area_t a = { d.x + x - half, d.y + y - half, d.x + x + half, d.y + y + half };
    lv_draw_fill_dsc_t dsc;
    lv_draw_fill_dsc_init(&dsc);
    dsc.radius = LV_RADIUS_CIRCLE;
    dsc.color = lit ? UI_COL_REWARD : UI_COL_PRIMARY;
    dsc.opa = lit ? LV_OPA_COVER : LV_OPA_50;
    lv_draw_fill(d.layer, &dsc, &a);
  }
}

void sceneDelete(lv_event_t* e) {
  lv_obj_t* scr = lv_event_get_target_obj(e);
  delete stateOf(scr);
  lv_obj_set_user_data(scr, nullptr);
}

void hintShow(SceneState* s, uint8_t which) {
  s->hintShown = which;
  s->hintAt = millis();
  lv_label_set_text(s->hint, s->hintText[which]);
}

} // namespace

void uiThemeInit() {
  lv_display_t* disp = lv_display_get_default();
  lv_theme_t* th = lv_theme_default_init(disp, UI_COL_PRIMARY, UI_COL_REWARD,
                                         true /* dark */, &dm_sans_14);
  lv_display_set_theme(disp, th);

  skyImage.header.magic = LV_IMAGE_HEADER_MAGIC;
  skyImage.header.cf = LV_COLOR_FORMAT_RGB565_SWAPPED;
  skyImage.header.w = sky::TILE_W;
  skyImage.header.h = sky::SIZE;
  skyImage.header.stride = sky::TILE_W * 2;
  skyImage.data_size = sky::TILE_W * sky::SIZE * 2;
  skyImage.data = reinterpret_cast<const uint8_t*>(sky::tile());
}

void uiScene(lv_obj_t* scr, sky::Scene kind) {
  SceneState* s = new SceneState();
  s->kind = kind;
  lv_obj_set_user_data(scr, s);
  lv_obj_set_scrollable(scr, false);
  lv_obj_set_style_bg_color(scr, UI_COL_BG, 0);
  lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_image_src(scr, &skyImage, 0);
  lv_obj_set_style_bg_image_tiled(scr, true, 0);
  lv_obj_add_event_cb(scr, sceneDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_add_event_cb(scr, sceneDelete, LV_EVENT_DELETE, nullptr);
}

void uiSceneKind(lv_obj_t* scr, sky::Scene kind) {
  SceneState* s = stateOf(scr);
  if (!s || s->kind == kind) return;
  s->kind = kind;
  lv_obj_invalidate(scr);
}

void uiSceneDots(lv_obj_t* scr, UiDots side, uint8_t count, uint8_t current, bool fill) {
  SceneState* s = stateOf(scr);
  if (!s || (s->side == side && s->dots == count && s->current == current && s->fill == fill))
    return;
  invalidateDots(scr, *s);
  s->side = side;
  s->dots = count;
  s->current = current;
  s->fill = fill;
  invalidateDots(scr, *s);
}

void uiSceneDotsChase(lv_obj_t* scr, bool on) {
  SceneState* s = stateOf(scr);
  if (!s || s->chase == on) return;
  s->chase = on;
  s->chaseAt = 0;
  invalidateDots(scr, *s);
}

lv_obj_t* uiSceneHint(lv_obj_t* scr, const char* action, const char* back) {
  SceneState* s = stateOf(scr);
  s->hint = uiLabelBox(scr, &dm_sans_12, UI_COL_INK_MUTED, 128);
  lv_obj_align(s->hint, LV_ALIGN_TOP_MID, 0, 209);
  uiSceneHintAction(scr, action, back);
  return s->hint;
}

void uiSceneHintText(lv_obj_t* scr, const char* first, const char* second) {
  SceneState* s = stateOf(scr);
  if (!s || !s->hint) return;
  strlcpy(s->hintText[0], first, sizeof(s->hintText[0]));
  strlcpy(s->hintText[1], second ? second : "", sizeof(s->hintText[1]));
  hintShow(s, 0);
}

void uiSceneHintAction(lv_obj_t* scr, const char* action, const char* back) {
  char first[28], second[28];
#ifdef FINAGOTCHI_PCB_V1
  snprintf(first, sizeof(first), "Push to %s", action);
  snprintf(second, sizeof(second), "Hold to %s", back);
#else
  snprintf(first, sizeof(first), "Hold left to %s", action);
  snprintf(second, sizeof(second), "Right to %s", back);
#endif
  uiSceneHintText(scr, first, second);
}

lv_obj_t* uiScenePet(lv_obj_t* scr) {
  SceneState* s = stateOf(scr);
  lv_obj_t* canvas = lv_canvas_create(scr);
  // A straight view of the sprite's framebuffer: both are big-endian RGB565.
  if (g_ui.pet->frameBuffer())
    lv_canvas_set_buffer(canvas, g_ui.pet->frameBuffer(), g_ui.pet->frameWidth(),
                         g_ui.pet->frameHeight(), LV_COLOR_FORMAT_RGB565_SWAPPED);
  lv_obj_set_pos(canvas, UI_PET_X, UI_PET_Y);
  g_ui.pet->setSceneOrigin(UI_PET_X, UI_PET_Y);
  s->pet = canvas;
  return canvas;
}

void uiSceneFrame(float nowSec, bool asleep) {
  if (uiCelebrateActive()) {   // the card covers the scene; its pet keeps eyes open
    buddiesBlink = false;
    return;
  }
  lv_obj_t* scr = lv_screen_active();
  SceneState* s = stateOf(scr);
  if (!s) return;
  uint32_t now = millis();

  // Clouds move before the pet draws, so its sky and the screen's agree.
  if (!asleep && now - driftAt >= DRIFT_MS) {
    driftAt = now;
    sky::drift(s->kind, invalidateRect, scr);
  }
  if (s->pet && !lv_obj_is_hidden(s->pet)) {
    g_ui.pet->render(nowSec);
    lv_obj_invalidate(s->pet);
  }
  if (asleep) return;
  // Redraw each small pet whole: a blink decided while drawing would show up
  // in only the part of it that something else happened to invalidate.
  bool blink = now % 3400 < 140;
  if (blink != buddiesBlink) {
    buddiesBlink = blink;
    for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++) {
      lv_obj_t* child = lv_obj_get_child(scr, static_cast<int32_t>(i));
      if (lv_obj_has_flag(child, BUDDY_FLAG)) lv_obj_invalidate(child);
    }
  }
  if (s->chase && s->dots && now - chaseAt >= CHASE_MS) {
    chaseAt = now;
    s->chaseAt = (s->chaseAt + 1) % s->dots;
    invalidateDots(scr, *s);
  }
  if (s->hint && s->hintText[1][0] && now - s->hintAt >= HINT_MS) hintShow(s, s->hintShown ^ 1);
}

// The app's skies are pale near the bottom, where white text would fade out.
void uiOnSky(lv_obj_t* label) {
  lv_obj_set_style_bg_color(label, UI_COL_BG, 0);
  lv_obj_set_style_bg_opa(label, LV_OPA_50, 0);
  lv_obj_set_style_radius(label, 12, 0);
}

void uiSceneRedraw() {
  if (lv_screen_active()) lv_obj_invalidate(lv_screen_active());
}

// --- widgets ---------------------------------------------------------------------

namespace {

constexpr int32_t REST_W = -9;   // an unfocused bubble is this much narrower
constexpr int32_t REST_H = -2;   // per side

void buddyDraw(lv_event_t* e) {
  lv_obj_t* obj = lv_event_get_target_obj(e);
  lv_layer_t* layer = lv_event_get_layer(e);
  const lv_area_t c = coordsOf(obj);
  int32_t size = c.x2 - c.x1 + 1;
  int32_t cx = (c.x1 + c.x2) / 2, cy = c.y1 + size * 52 / 100;

  lv_draw_fill_dsc_t dsc;
  lv_draw_fill_dsc_init(&dsc);
  dsc.radius = LV_RADIUS_CIRCLE;
  dsc.color = UI_COL_CLOUD;
  int32_t w = LV_MAX(size * 15 / 100, 3), h = buddiesBlink ? 2 : LV_MAX(size * 26 / 100, 5);
  int32_t gap = LV_MAX(size * 7 / 100, 1);
  for (int side = 0; side < 2; side++) {
    int32_t x = side ? cx + gap + 1 : cx - gap - w;
    lv_area_t eye = { x, cy - h / 2, x + w - 1, cy - h / 2 + h - 1 };
    lv_draw_fill(layer, &dsc, &eye);
  }
  dsc.opa = LV_OPA_50;   // bubble highlight
  int32_t dot = LV_MAX(size / 9, 2), off = size * 24 / 100;
  lv_area_t shine = { c.x1 + off, c.y1 + off - dot / 2, c.x1 + off + dot, c.y1 + off - dot / 2 + dot };
  lv_draw_fill(layer, &dsc, &shine);
}

} // namespace

lv_obj_t* uiLabel(lv_obj_t* parent, const lv_font_t* font, lv_color_t color) {
  lv_obj_t* l = lv_label_create(parent);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, color, 0);
  lv_label_set_text(l, "");
  return l;
}

lv_obj_t* uiLabelBox(lv_obj_t* parent, const lv_font_t* font, lv_color_t color,
                     int32_t w, lv_text_align_t align) {
  lv_obj_t* l = uiLabel(parent, font, color);
  lv_obj_set_size(l, w, lv_font_get_line_height(font));
  lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  lv_obj_set_style_text_align(l, align, 0);
  return l;
}

lv_obj_t* uiBox(lv_obj_t* parent, int32_t w, int32_t h) {
  lv_obj_t* o = lv_obj_create(parent);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, w, h);
  lv_obj_set_scrollable(o, false);
  return o;
}

lv_obj_t* uiBubble(lv_obj_t* parent, int32_t w, int32_t h) {
  lv_obj_t* o = uiBox(parent, w, h);
  lv_obj_set_scroll_on_focus(o, false);
  lv_obj_set_style_radius(o, UI_RADIUS_CARD, 0);
  lv_obj_set_style_bg_color(o, UI_COL_BG, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_50, 0);
  lv_obj_set_style_bg_color(o, UI_COL_CLOUD, LV_STATE_FOCUSED);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_STATE_FOCUSED);
  lv_obj_set_style_transform_width(o, REST_W, 0);
  lv_obj_set_style_transform_height(o, REST_H, 0);
  return o;
}

void uiBubbleFocus(lv_obj_t* bubble, bool focused, bool animate) {
  // 0 = at rest, 100 = full size; the spring briefly goes past 100.
  lv_anim_exec_xcb_t grow = [](void* o, int32_t v) {
    lv_obj_t* obj = static_cast<lv_obj_t*>(o);
    lv_obj_set_style_transform_width(obj, REST_W - REST_W * v / 100, 0);
    lv_obj_set_style_transform_height(obj, REST_H - REST_H * v / 100, 0);
  };
  lv_anim_delete(bubble, grow);
  if (!animate) { grow(bubble, focused ? 100 : 0); return; }
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, bubble);
  lv_anim_set_values(&a, focused ? 0 : 100, focused ? 100 : 0);
  lv_anim_set_duration(&a, focused ? 260 : 110);
  lv_anim_set_path_cb(&a, focused ? lv_anim_path_overshoot : lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&a, grow);
  lv_anim_start(&a);
}

lv_obj_t* uiBubbleList(lv_obj_t* parent, int32_t w, int32_t h, int32_t gap) {
  lv_obj_t* list = uiBox(parent, w, h);
  lv_obj_set_scrollable(list, true);
  lv_obj_set_style_pad_row(list, gap, 0);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(list, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
  lv_obj_set_scroll_elastic(list, false);
  return list;
}

void uiCard(lv_obj_t* obj) {
  lv_obj_set_style_bg_color(obj, UI_COL_CLOUD, 0);
  lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(obj, UI_RADIUS_CARD, 0);
  lv_obj_set_style_border_width(obj, 4, 0);
  lv_obj_set_style_border_color(obj, UI_COL_PRIMARY, 0);
}

lv_obj_t* uiButton(lv_obj_t* parent, const char* text, int32_t w) {
  lv_obj_t* b = uiBox(parent, w, 34);
  lv_obj_set_style_radius(b, UI_RADIUS_PILL, 0);
  lv_obj_set_style_bg_color(b, UI_COL_PRIMARY, 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_t* l = uiLabel(b, &dm_sans_16, UI_COL_ON_PRIMARY);
  lv_label_set_text(l, text);
  lv_obj_center(l);
  return b;
}

lv_obj_t* uiIcon(lv_obj_t* parent, const lv_image_dsc_t* icon) {
  lv_obj_t* i = lv_image_create(parent);
  lv_image_set_src(i, icon);
  return i;
}

lv_obj_t* uiBuddy(lv_obj_t* parent, int32_t size) {
  lv_obj_t* o = uiBox(parent, size, size);
  lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(o, 2, 0);
  lv_obj_set_style_border_color(o, UI_COL_CLOUD, 0);
  lv_obj_set_style_border_opa(o, LV_OPA_60, 0);
  lv_obj_add_flag(o, BUDDY_FLAG);
  lv_obj_add_event_cb(o, buddyDraw, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

void uiBuddyStage(lv_obj_t* buddy, uint8_t stage) {
  // Body colors from pet.cpp. The egg is darker here, or its eyes disappear.
  static const uint32_t COLORS[] = { 0xB9A68C, 0xF59E0B, 0x3B82F6, 0x6366F1 };
  lv_obj_set_style_bg_color(buddy, lv_color_hex(COLORS[stage < 4 ? stage : 0]), 0);
}

// --- motion ----------------------------------------------------------------------

namespace {

void animTranslateY(void* o, int32_t v) {
  lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(o), v, 0);
}

// Always ends at 0, so an interrupted move can never leave an object displaced
// (translate is relative to the layout, unlike lv_obj_set_y).
void move(lv_obj_t* obj, int32_t from, int32_t to, uint32_t ms, uint32_t backMs,
          lv_anim_path_cb_t path) {
  if (!obj) return;
  lv_anim_delete(obj, animTranslateY);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, obj);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  if (backMs) lv_anim_set_playback_duration(&a, backMs);
  lv_anim_set_path_cb(&a, path);
  lv_anim_set_exec_cb(&a, animTranslateY);
  lv_anim_start(&a);
}

} // namespace

void uiPopIn(lv_obj_t* obj, int32_t from) { move(obj, from, 0, 300, 0, lv_anim_path_overshoot); }
void uiPress(lv_obj_t* obj) { move(obj, 0, 3, 70, 110, lv_anim_path_ease_out); }
void uiNudge(lv_obj_t* obj, int32_t distance) { move(obj, 0, distance, 90, 130, lv_anim_path_ease_out); }
