/*
  screen_style.cpp — clothes and mood pickers.

  The pet tries on every choice live while the crown turns; push keeps it,
  hold goes back to the menu and leaves the pet as it was. Trying on is local
  (FinagotchiPet::setPreview): the phone and nearby pets only hear about a
  choice once it's kept. Widgets are built lazily and freed on exit.
*/

#include "ui_internal.h"
#include "feedback.h"

namespace {

const char* const CLOTHES[kItemCount] = {
  "No outfit", "Crown", "Glasses", "Bow tie", "Halo", "Diamond", "T-shirt",
};
const char* const MOODS[kMoodCount] = {
  "Calm", "Happy", "Excited", "Waiting", "Sleepy", "Sad",
};

lv_obj_t* styleScr;
lv_obj_t* nameLabel;
lv_obj_t* arrow[2];
StylePicker picker = StylePicker::Clothes;
uint8_t selected = 0;
uint8_t current = 0;

bool clothes() { return picker == StylePicker::Clothes; }

uint8_t optionCount() {
  return static_cast<uint8_t>(clothes() ? kItemCount : kMoodCount);
}

const char* optionName(uint8_t i) { return clothes() ? CLOTHES[i] : MOODS[i]; }

void show(int8_t direction) {
  char buf[32];
  snprintf(buf, sizeof(buf), selected == current ? "%s " LV_SYMBOL_OK : "%s", optionName(selected));
  lv_label_set_text(nameLabel, buf);
  uiSceneDots(styleScr, UiDots::Top, optionCount(), selected);
  uiSceneHintAction(styleScr, selected == current ? "keep it" : (clothes() ? "wear it" : "set it"));
  g_ui.pet->setPreview(clothes() ? static_cast<PetItem>(selected) : g_ui.pet->item(),
                       clothes() ? g_ui.pet->mood() : static_cast<PetMoodId>(selected),
                       millis() / 1000.0f);
  if (!direction) return;
  uiPopIn(nameLabel, 8);
  uiNudge(arrow[direction > 0], -3);
}

void buildStyleScreen() {
  styleScr = lv_obj_create(nullptr);
  uiScene(styleScr, sky::Scene::STAGE);
  uiScenePet(styleScr);

  lv_obj_t* title = uiLabel(styleScr, &dm_sans_16, UI_COL_TEXT);
  lv_label_set_text(title, clothes() ? "Clothes" : "Mood");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 18);

  for (uint8_t i = 0; i < 2; i++) {
    arrow[i] = uiBox(styleScr, 28, 28);
    lv_obj_set_style_radius(arrow[i], LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(arrow[i], UI_COL_PRIMARY, 0);
    lv_obj_set_style_bg_opa(arrow[i], LV_OPA_COVER, 0);
    lv_obj_align(arrow[i], i ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, i ? -10 : 10, 0);
    lv_obj_t* glyph = uiLabel(arrow[i], &dm_sans_14, UI_COL_INK);
    lv_label_set_text(glyph, i ? LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT);
    lv_obj_center(glyph);
  }

  nameLabel = uiLabel(styleScr, &dm_sans_20, UI_COL_INK);
  lv_obj_align(nameLabel, LV_ALIGN_TOP_MID, 0, 180);
  uiSceneHint(styleScr, "wear it");
}

} // namespace

void uiScreenStyleShow(StylePicker kind) {
  picker = kind;
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (freeMenu) uiScreenMenuShrink();
  if (!styleScr) { buildStyleScreen(); g_ui.styleScreen = styleScr; }

  // A nap or a game the pet started by itself isn't its real mood.
  g_ui.pet->setPreview(g_ui.pet->item(), PetMoodId::MOOD_CALM, millis() / 1000.0f);
  current = static_cast<uint8_t>(clothes() ? static_cast<uint8_t>(g_ui.pet->item())
                                           : static_cast<uint8_t>(g_ui.pet->mood()));
  selected = current < optionCount() ? current : 0;
  uiGroupSet(nullptr, 0, false);
  show(0);
  lv_screen_load_anim(styleScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeMenu);
  if (freeMenu) uiScreenMenuFreed();
}

void uiScreenStyleFreed() {
  g_ui.pet->clearPreview(millis() / 1000.0f);
  styleScr = nameLabel = arrow[0] = arrow[1] = nullptr;
  g_ui.styleScreen = nullptr;
}

bool uiScreenStyleActive() {
  return styleScr && lv_screen_active() == styleScr;
}

void uiScreenStyleNext() {
  if (!styleScr) return;
  selected = (selected + 1) % optionCount();
  show(1);
}

void uiScreenStylePrev() {
  if (!styleScr) return;
  selected = (selected + optionCount() - 1) % optionCount();
  show(-1);
}

void uiScreenStyleActivate(float nowSec) {
  if (!styleScr) return;
  if (clothes()) {
    if (g_ui.actions.selectItem) g_ui.actions.selectItem(selected);
  } else {
    if (g_ui.actions.selectMood) g_ui.actions.selectMood(selected, nowSec);
  }
  feedback::chime();
  g_ui.pet->react(PetReaction::REACT_JUMP, nowSec);
  uiScreenPetShow();
}

void uiScreenStyleBack() {
  if (!styleScr) return;
  uiScreenMenuShow();
}
