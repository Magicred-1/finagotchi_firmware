/*
  screen_menu.cpp — the menu: one list of bubbles with pixel icons.

  Frequent actions come first, and the last used row stays focused across
  rebuilds. The focused bubble sits in the middle, white and a little wider;
  the line under the title says what it does. The screen is built lazily and
  freed on exit to protect the heap. The focus group holds the rows
  (uiGroupSet); BLE/state actions live in main.cpp (ui::Actions).
*/

#include "ui_internal.h"
#include "../version.h"   // FW_VERSION for the Update row's info word

namespace {

enum Row : uint8_t {
  ROW_FEED, ROW_PLAY, ROW_NEARBY, ROW_PORTFOLIO, ROW_CLOTHES, ROW_MOOD,
  ROW_UNITS, ROW_WIFI, ROW_UPDATE, ROW_LOCK, ROW_POWER, ROW_COUNT,
};

struct RowDef {
  const char* name;
  const lv_image_dsc_t* icon;
  const char* about;    // under the title
  const char* action;   // "Push to ..."
};
const RowDef ROWS[ROW_COUNT] = {
  { "Feed",       &icon_feed,    "A treat for your pet",  "feed" },
  { "Play",       &icon_play,    "Games with your pet",   "open" },
  { "Nearby",     &icon_nearby,  "Wave at other pets",    "open" },
  { "Portfolio",  &icon_coins,   "Plans and next buys",   "open" },
  { "Clothes",    &icon_clothes, "Try on an outfit",      "open" },
  { "Mood",       &icon_mood,    "How it looks at you",   "open" },
  { "Units",      &icon_units,   "Amounts in USD or SOL", "switch" },
  { "Wi-Fi",      &icon_wifi,    "Pair with the app",     "open" },
  { "Update",     &icon_update,  "Look for new firmware", "check" },
  { "Code lock",  &icon_lock,    "Keep plans private",    "open" },
  { "Ship mode",  &icon_moon,    "Turns the device off",  "turn off" },
};

char accessoryName[12] = "none";
char moodName[12] = "calm";
char lockName[8] = "off";
char wifiName[33] = "not set";

lv_obj_t* menuScr;
lv_obj_t* list;
lv_obj_t* about;
uint8_t menuFocusIdx = 0;
lv_obj_t* row[ROW_COUNT];
lv_obj_t* rowIcon[ROW_COUNT];
lv_obj_t* rowName[ROW_COUNT];
lv_obj_t* rowInfo[ROW_COUNT];

// The middle row lands on y 124. Padding lets every row reach it.
constexpr int32_t ROW_W = 192;
constexpr int32_t ROW_H = 46;
constexpr int32_t ROW_GAP = 4;
constexpr int32_t ROW_PITCH = ROW_H + ROW_GAP;
constexpr int32_t LIST_Y = 51;
constexpr int32_t LIST_VIEW_H = 3 * ROW_H + 2 * ROW_GAP;

uint8_t indexOf(lv_obj_t* obj) {
  return static_cast<uint8_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(obj)));
}

const char* infoText(uint8_t i) {
  switch (i) {
    case ROW_CLOTHES: return accessoryName;
    case ROW_MOOD:    return moodName;
    case ROW_UNITS:   return g_ui.amountInSol ? "SOL" : "USD";
    case ROW_WIFI:    return wifiName;
    case ROW_UPDATE:  return FW_VERSION;
    case ROW_LOCK:    return lockName;
    default:          return "";
  }
}

void infoFill() {
  if (!list) return;
  for (uint8_t i = 0; i < ROW_COUNT; i++) lv_label_set_text(rowInfo[i], infoText(i));
}

void rowPaint(uint8_t i, bool focused) {
  lv_obj_set_style_text_color(rowName[i], focused ? UI_COL_INK : UI_COL_TEXT, 0);
  lv_obj_set_style_text_color(rowInfo[i], focused ? UI_COL_INK_MUTED : UI_COL_MUTED, 0);
}

void rowFocused(lv_event_t* e) {
  uint8_t i = indexOf(lv_event_get_target_obj(e));
  menuFocusIdx = i;
  lv_obj_scroll_to_y(list, static_cast<int32_t>(i) * ROW_PITCH, LV_ANIM_ON);
  rowPaint(i, true);
  uiBubbleFocus(row[i], true);
  uiNudge(rowIcon[i], -4);
  lv_label_set_text(about, ROWS[i].about);
  uiSceneDots(menuScr, UiDots::Right, ROW_COUNT, i);
  uiSceneHintAction(menuScr, ROWS[i].action);
}

void rowDefocused(lv_event_t* e) {
  uint8_t i = indexOf(lv_event_get_target_obj(e));
  rowPaint(i, false);
  uiBubbleFocus(row[i], false);
}

void activate(uint8_t idx, float nowSec) {
  ui::Actions& a = g_ui.actions;
  if (idx == ROW_PORTFOLIO && g_ui.locked) { uiScreenLockShow(0); return; }
  switch (idx) {
    case ROW_FEED:
      if (a.feedPet) a.feedPet(nowSec);
      uiScreenPetShow();
      break;
    case ROW_PLAY:      uiScreenGamesShow(); break;
    case ROW_NEARBY:    uiScreenNearbyShow(); break;
    case ROW_PORTFOLIO: uiScreenDcaShow(); break;
    case ROW_UNITS:
      if (g_ui.solUsd > 0.0f) {
        uiScreenDcaToggleAmountUnit();
        infoFill();
        uiNudge(rowInfo[idx], g_ui.amountInSol ? -4 : 4);
      } else {
        ui::enqueueToast("No SOL price yet");
      }
      break;
    case ROW_CLOTHES:   uiScreenStyleShow(StylePicker::Clothes); break;
    case ROW_MOOD:      uiScreenStyleShow(StylePicker::Mood); break;
    case ROW_WIFI:
      if (a.startPairing) a.startPairing();
      uiScreenConnectShow();
      break;
    case ROW_UPDATE:    if (a.checkUpdate) a.checkUpdate(); break;
    case ROW_LOCK:      if (a.parentalLock) a.parentalLock(); break;
    case ROW_POWER:     if (a.shippingSleep) a.shippingSleep(); break;
  }
}

void buildMenuScreen() {
  menuScr = lv_obj_create(nullptr);
  uiScene(menuScr, sky::Scene::LIST);

  lv_obj_t* title = uiLabel(menuScr, &dm_sans_16, UI_COL_TEXT);
  lv_label_set_text(title, "Apps");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 11);
  about = uiLabelBox(menuScr, &dm_sans_12, UI_COL_MUTED, 150);
  lv_obj_align(about, LV_ALIGN_TOP_MID, 0, 32);

  list = uiBubbleList(menuScr, ROW_W + 8, LIST_VIEW_H, ROW_GAP);
  lv_obj_align(list, LV_ALIGN_TOP_MID, 0, LIST_Y);
  lv_obj_set_style_pad_ver(list, ROW_PITCH, 0);

  for (uint8_t i = 0; i < ROW_COUNT; i++) {
    row[i] = uiBubble(list, ROW_W, ROW_H);
    lv_obj_set_user_data(row[i], reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    lv_obj_add_event_cb(row[i], rowFocused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(row[i], rowDefocused, LV_EVENT_DEFOCUSED, nullptr);

    rowIcon[i] = uiIcon(row[i], ROWS[i].icon);
    lv_obj_align(rowIcon[i], LV_ALIGN_LEFT_MID, 20, 0);

    rowName[i] = uiLabel(row[i], &dm_sans_16, UI_COL_TEXT);
    lv_label_set_text(rowName[i], ROWS[i].name);
    lv_obj_align(rowName[i], LV_ALIGN_LEFT_MID, 54, 0);

    rowInfo[i] = uiLabelBox(row[i], &dm_sans_12, UI_COL_MUTED, 50, LV_TEXT_ALIGN_RIGHT);
    lv_obj_align(rowInfo[i], LV_ALIGN_RIGHT_MID, -18, 0);
  }

  uiSceneHint(menuScr, ROWS[menuFocusIdx].action);
  infoFill();
}

} // namespace

void uiScreenMenuShow() {
  bool freeDca = uiScreenDcaOnList();
  if (freeDca) uiScreenDcaShrinkList();
  uiScreenDcaReleaseDetail();
  if (!menuScr) { buildMenuScreen(); g_ui.menuScreen = menuScr; }
  if (menuFocusIdx >= ROW_COUNT) menuFocusIdx = 0;
  const uint8_t focus = menuFocusIdx;   // filling the group focuses row 0
  uiGroupSet(row, ROW_COUNT, false);
  lv_group_focus_obj(row[focus]);
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, static_cast<int32_t>(focus) * ROW_PITCH, LV_ANIM_OFF);
  lv_obj_t* cur = lv_screen_active();
  bool freeOta = g_ui.otaScreen && cur == g_ui.otaScreen;
  bool freeConnect = g_ui.connectScreen && cur == g_ui.connectScreen;
  bool freeNearby = g_ui.nearbyScreen && cur == g_ui.nearbyScreen;
  bool freeStyle = g_ui.styleScreen && cur == g_ui.styleScreen;
  bool freeGames = g_ui.gamesScreen && cur == g_ui.gamesScreen;
  lv_screen_load_anim(menuScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0,
                      freeDca || freeOta || freeConnect || freeNearby || freeStyle || freeGames);
  if (freeDca) uiScreenDcaListFreed();
  if (freeOta) uiScreenOtaFreed();
  if (freeConnect) uiScreenConnectFreed();
  if (freeNearby) uiScreenNearbyFreed();
  if (freeStyle) uiScreenStyleFreed();
  if (freeGames) uiScreenGamesFreed();
}

void uiScreenMenuShrink() {
  if (!menuScr || !list) return;
  uiGroupSet(nullptr, 0, false);
  lv_obj_delete(list);   // rows go with it, and LVGL drops their animations
  list = nullptr;
  for (uint8_t i = 0; i < ROW_COUNT; i++) row[i] = nullptr;
}

void uiScreenMenuFreed() {
  for (uint8_t i = 0; i < ROW_COUNT; i++) row[i] = nullptr;
  menuScr = list = about = nullptr;
  g_ui.menuScreen = nullptr;
}

void uiScreenMenuBack() {
  if (!menuScr) return;
  uiScreenPetShow();   // one flat list: back always lands on the pet screen
}

void uiScreenMenuActivate(float nowSec) {
  if (!menuScr) return;
  lv_obj_t* f = lv_group_get_focused(g_ui.group);
  if (!f) return;
  uint8_t idx = indexOf(f);
  uiPress(row[idx]);
  activate(idx, nowSec);
}

bool uiScreenMenuFocusAdvance() {
  if (!menuScr) return false;
  lv_obj_t* f = lv_group_get_focused(g_ui.group);
  if (!f || f == row[ROW_COUNT - 1]) lv_group_focus_obj(row[0]);
  else lv_group_focus_next(g_ui.group);
  return true;
}

bool uiScreenMenuFocusPrev() {
  if (!menuScr) return false;
  lv_obj_t* f = lv_group_get_focused(g_ui.group);
  if (!f || f == row[0]) lv_group_focus_obj(row[ROW_COUNT - 1]);
  else lv_group_focus_prev(g_ui.group);
  return true;
}

// Name caches are always written (BLE writes may arrive before the screen
// is ever built); the builder reads them on first show.
void uiScreenMenuSetAccessory(const char* name) {
  strlcpy(accessoryName, name, sizeof(accessoryName));
  infoFill();
}

void uiScreenMenuSetMood(const char* name) {
  strlcpy(moodName, name, sizeof(moodName));
  infoFill();
}

// The menu has no backdrop row: a theme from the app recolors the sky.
void uiScreenMenuSetBackdrop(const char*) {
  static uint8_t shown = 0;
  if (g_ui.pet->sceneTheme() == shown) return;
  shown = g_ui.pet->sceneTheme();
  uiSceneRedraw();
}

void uiScreenMenuSetLock(const char* name) {
  strlcpy(lockName, name, sizeof(lockName));
  infoFill();
}

void uiScreenMenuSetWifi(const char* name) {
  strlcpy(wifiName, name, sizeof(wifiName));
  infoFill();
}
