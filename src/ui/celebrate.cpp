/*
  celebrate.cpp — the two moments worth stopping for: a new life stage (the
  pet dancing in its sky) and a longer streak (a big number under a pixel
  flame). Full screen on lv_layer_top, with confetti in the brand colours and a
  fanfare. Any input or a few seconds close it, and the pet dances. Nothing is
  kept while it is closed.

  One transparent layer draws everything that moves from the elapsed time, so
  there are no per-piece objects and only the pieces' own pixels are redrawn.
  Order: background, pet, confetti, words. ui.cpp decides when: on the home
  screen, never over a menu or a game.
*/

#include "ui_internal.h"
#include "../feedback.h"

namespace {

constexpr uint32_t SHOW_MS = 3800;
constexpr uint32_t GUARD_MS = 600;    // a turn already under way mustn't close it
constexpr uint32_t BURST_MS = 1600;
constexpr uint32_t SECOND_MS = 1000;  // milestones burst twice
constexpr uint8_t PIECES = 28;

constexpr int32_t FLAME_BLOCK = 8;
constexpr int32_t FLAME_X = 88, FLAME_Y = 50;
// The stats row's flame (tools/make_icons.py), drawn four times its size.
const char* const FLAME[8] = {
  "....R...", "...RR...", "..RRR.R.", ".RRORRR.",
  ".ROOOORR", "RROYYOOR", ".ROYYYR.", "..RRRR..",
};

lv_obj_t* card;
lv_obj_t* fx;        // confetti and flame
lv_obj_t* petView;   // the live pet, on the level-up card only
lv_timer_t* tick;
Celebration kindShown;
uint32_t startedAt;
uint32_t age;        // ms on screen at the last tick; the draw uses this
bool twice;

void fill(lv_layer_t* layer, const lv_area_t& a, lv_color_t color, int32_t radius = 0) {
  lv_draw_fill_dsc_t dsc;
  lv_draw_fill_dsc_init(&dsc);
  dsc.color = color;
  dsc.radius = radius;
  lv_draw_fill(layer, &dsc, &a);
}

// Where piece i of a burst is, `ms` after it started.
bool piece(uint8_t i, int32_t ms, lv_area_t& a) {
  if (ms < 0 || ms >= static_cast<int32_t>(BURST_MS)) return false;
  const float t = ms / 1000.0f;
  const float angle = i * 2.39996f;              // golden angle: an even spread
  const float speed = 70.0f + (i * 37 % 90);     // px/s
  const float out = 36.0f + speed * t;            // starts around the pet, not on it
  const int32_t x = 120 + static_cast<int32_t>(cosf(angle) * out);
  const int32_t y = 104 + static_cast<int32_t>(sinf(angle) * out - 55.0f * t + 110.0f * t * t);
  const int32_t half = ms > static_cast<int32_t>(BURST_MS) - 450 ? 1 : 2 + i % 2;
  a = { x - half, y - half, x + half, y + half };
  return true;
}

// The flame's tip leans left and right.
int32_t flameLean(uint32_t ms) { return (ms / 180) % 2 ? 3 : -1; }

void draw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);

  static const uint32_t COLORS[] = { 0x8EBCF3, 0xF6FAFF, 0xFFD98A };
  for (uint8_t b = 0; b < (twice ? 2 : 1); b++)
    for (uint8_t i = 0; i < PIECES; i++) {
      lv_area_t a;
      if (piece(i, static_cast<int32_t>(age) - static_cast<int32_t>(b * SECOND_MS), a))
        fill(layer, a, lv_color_hex(COLORS[(i + b) % 3]));
    }

  if (kindShown == Celebration::Streak) {
    for (int row = 0; row < 8; row++)
      for (int col = 0; col < 8; col++) {
        const char c = FLAME[row][col];
        if (c == '.') continue;
        const int32_t x = FLAME_X + col * FLAME_BLOCK + (row < 3 ? flameLean(age) : 0);
        const int32_t y = FLAME_Y + row * FLAME_BLOCK;
        fill(layer, { x, y, x + FLAME_BLOCK - 1, y + FLAME_BLOCK - 1 },
             lv_color_hex(c == 'R' ? 0xF36F7C : c == 'O' ? 0xF8B43C : 0xFFD98A));
      }
  }
}

void invalidatePieces(uint32_t ms) {
  for (uint8_t b = 0; b < (twice ? 2 : 1); b++)
    for (uint8_t i = 0; i < PIECES; i++) {
      lv_area_t a;
      if (piece(i, static_cast<int32_t>(ms) - static_cast<int32_t>(b * SECOND_MS), a))
        lv_obj_invalidate_area(fx, &a);
    }
}

void close() {
  lv_timer_delete(tick);
  tick = nullptr;
  lv_obj_delete(card);
  card = fx = petView = nullptr;
  const float now = millis() / 1000.0f;
  g_ui.pet->react(PetReaction::REACT_DANCE, now);
  g_ui.pet->sparkleBurst(now);
}

void step(lv_timer_t*) {
  invalidatePieces(age);      // where they were
  age = millis() - startedAt;
  if (age >= SHOW_MS) { close(); return; }
  invalidatePieces(age);      // where they are
  if (kindShown == Celebration::Streak) {
    const lv_area_t flame = { FLAME_X - 1, FLAME_Y, FLAME_X + 8 * FLAME_BLOCK + 3,
                              FLAME_Y + 3 * FLAME_BLOCK };
    lv_obj_invalidate_area(fx, &flame);
  } else {
    g_ui.pet->render(millis() / 1000.0f);
    lv_obj_invalidate(petView);
  }
}

lv_obj_t* line(const lv_font_t* font, lv_color_t color, int32_t y, const char* text) {
  lv_obj_t* l = uiLabelBox(card, font, color, 200);
  lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
  lv_label_set_text(l, text);
  uiPopIn(l, 18);
  return l;
}

const char* streakWords(uint32_t days) {
  switch (days) {
    case 2:   return "Two in a row";
    case 3:   return "Three days strong";
    case 7:   return "One whole week";
    case 14:  return "Two weeks strong";
    case 30:  return "A whole month";
    case 50:  return "Fifty days";
    case 100: return "Triple digits";
    case 365: return "One full year";
    default:  return "Keep it going";
  }
}

bool milestone(uint32_t days) {
  return days == 7 || days == 14 || days == 30 || days == 50 || days % 100 == 0 || days == 365;
}

} // namespace

bool uiCelebrateActive() { return card != nullptr; }

bool uiCelebrateDismiss() {
  if (!card || millis() - startedAt < GUARD_MS) return false;
  close();
  return true;
}

void uiCelebrateShow(Celebration kind, uint32_t value) {
  if (card || kind == Celebration::None) return;
  kindShown = kind;
  startedAt = millis();
  age = 0;
  twice = kind == Celebration::Stage || milestone(value);

  card = uiBox(lv_layer_top(), 240, 240);
  if (kind == Celebration::Stage) {
    const uint8_t stage = static_cast<uint8_t>(value > 12 ? 12 : (value < 1 ? 1 : value));
    uiScene(card, sky::Scene::STAGE);
    petView = uiScenePet(card);
    uiSceneDots(card, UiDots::Top, 12, stage - 1, true);
    g_ui.pet->react(PetReaction::REACT_DANCE, startedAt / 1000.0f);
    g_ui.pet->render(startedAt / 1000.0f);
  } else {
    lv_obj_set_style_bg_color(card, UI_COL_BG, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  }
  fx = uiBox(card, 240, 240);
  lv_obj_add_event_cb(fx, draw, LV_EVENT_DRAW_MAIN_END, nullptr);

  char big[24], small[24];
  if (kind == Celebration::Stage) {
    char grew[40];
    snprintf(grew, sizeof(grew), "%.20s grew up", uiScreenPetName());
    line(&dm_sans_14, UI_COL_PRIMARY, 19, grew);
    line(&dm_sans_20, UI_COL_TEXT, 37, uiStageName(static_cast<uint8_t>(value)));
    snprintf(small, sizeof(small), "Stage %u of 12", static_cast<unsigned>(value));
    line(&dm_sans_16, UI_COL_INK, 188, small);
  } else {
    line(&dm_sans_14, UI_COL_PRIMARY, 28, "Day streak");
    uiFmtVal(value, big, sizeof(big));
    line(&dm_sans_44, UI_COL_TEXT, 118, big);
    line(&dm_sans_16, UI_COL_MUTED, 172, streakWords(value));
  }

  tick = lv_timer_create(step, 33, nullptr);
  feedback::fanfare();
}
