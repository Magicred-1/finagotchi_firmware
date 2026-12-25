/*
  theme.h — the landing page's look for the LVGL screens.

  Every screen is a scene from sky.h: a blue gradient with pixel clouds and a
  white cloud floor. Controls are bubbles on top of it. The focused bubble
  turns white and pops a little wider; the others stay see-through blue.

  Text on the sky uses UI_COL_TEXT / UI_COL_MUTED. Text on white (the cloud
  floor, focused bubbles, dialogs) uses UI_COL_INK / UI_COL_INK_MUTED.

  The display is a 240x240 ROUND panel. At height y only
  2 * sqrt(120^2 - (120 - y)^2) px are visible, e.g. 112 px at y 15 or 225.
*/

#pragma once

#include <lvgl.h>
#include "../sky.h"
#include "icons.h"

LV_FONT_DECLARE(dm_sans_12)
LV_FONT_DECLARE(dm_sans_14)
LV_FONT_DECLARE(dm_sans_16)
LV_FONT_DECLARE(dm_sans_20)
LV_FONT_DECLARE(dm_sans_28)
LV_FONT_DECLARE(dm_sans_44)

// --- colors, from the website's stylesheet ---
#define UI_COL_BG             lv_color_hex(0x0B2858)
#define UI_COL_TEXT           lv_color_hex(0xF6FAFF)
#define UI_COL_MUTED          lv_color_hex(0xD3E4F7)
#define UI_COL_CLOUD          lv_color_hex(0xF6FAFF)
#define UI_COL_INK            lv_color_hex(0x0B2858)
#define UI_COL_INK_MUTED      lv_color_hex(0x46648F)
#define UI_COL_PRIMARY        lv_color_hex(0x8DC9F6)
#define UI_COL_ON_PRIMARY     lv_color_hex(0x102E55)
#define UI_COL_REWARD         lv_color_hex(0xFFD98A)
#define UI_COL_ON_REWARD      lv_color_hex(0x30240F)
#define UI_COL_DANGER         lv_color_hex(0xF36F7C)

constexpr int32_t UI_RADIUS_CARD = 26;
constexpr int32_t UI_RADIUS_PILL = LV_RADIUS_CIRCLE;

void uiThemeInit();   // call after uiDisplayInit

// --- scenes -------------------------------------------------------------------

// Turns a screen into a sky scene. Its small state is freed with the screen.
void uiScene(lv_obj_t* scr, sky::Scene kind);
void uiSceneKind(lv_obj_t* scr, sky::Scene kind);

// Position dots along the bezel: on the right for lists, at the top when the
// middle of the screen is taken. `fill` lights every dot up to `current`.
enum class UiDots : uint8_t { Right, Top };
void uiSceneDots(lv_obj_t* scr, UiDots side, uint8_t count, uint8_t current,
                 bool fill = false);
void uiSceneDotsChase(lv_obj_t* scr, bool on);   // running light: waiting

// Control hint on the cloud floor. Both lines don't fit the round panel side
// by side, so they take turns. `action` finishes "Push to ...".
lv_obj_t* uiSceneHint(lv_obj_t* scr, const char* action, const char* back = "go back");
void uiSceneHintText(lv_obj_t* scr, const char* first, const char* second);
void uiSceneHintAction(lv_obj_t* scr, const char* action, const char* back = "go back");

// The live pet, at the same spot on every screen that shows it.
constexpr int32_t UI_PET_X = 40;
constexpr int32_t UI_PET_Y = 36;
lv_obj_t* uiScenePet(lv_obj_t* scr);

void uiSceneFrame(float nowSec, bool asleep);   // pet frame, clouds, dots, hints
void uiSceneRedraw();                           // the sky theme changed
void uiOnSky(lv_obj_t* label);                  // backing for text low on the sky

// --- widgets ------------------------------------------------------------------

lv_obj_t* uiLabel(lv_obj_t* parent, const lv_font_t* font, lv_color_t color);
// Fixed, centered box for text that changes; longer text ends in "...".
lv_obj_t* uiLabelBox(lv_obj_t* parent, const lv_font_t* font, lv_color_t color,
                     int32_t w, lv_text_align_t align = LV_TEXT_ALIGN_CENTER);

lv_obj_t* uiBox(lv_obj_t* parent, int32_t w, int32_t h);   // bare container
lv_obj_t* uiBubble(lv_obj_t* parent, int32_t w, int32_t h);
void uiBubbleFocus(lv_obj_t* bubble, bool focused, bool animate = true);
lv_obj_t* uiBubbleList(lv_obj_t* parent, int32_t w, int32_t h, int32_t gap);
void uiCard(lv_obj_t* obj);                                // white dialog bubble
lv_obj_t* uiButton(lv_obj_t* parent, const char* text, int32_t w);
lv_obj_t* uiIcon(lv_obj_t* parent, const lv_image_dsc_t* icon);

// A palm-sized pet: colored by life stage, with eyes that blink.
lv_obj_t* uiBuddy(lv_obj_t* parent, int32_t size);
void uiBuddyStage(lv_obj_t* buddy, uint8_t stage);

// --- motion -------------------------------------------------------------------
// Layer-free on purpose: transform_scale and object opacity make LVGL render
// through an ARGB buffer (~33 KB for a menu row) that this heap never has, and
// the object blinks out. Translate, size and color draw straight to the screen.

void uiPopIn(lv_obj_t* obj, int32_t from = 14);   // springs up into place
void uiPress(lv_obj_t* obj);                      // a small physical push
void uiNudge(lv_obj_t* obj, int32_t distance);    // hop and return
