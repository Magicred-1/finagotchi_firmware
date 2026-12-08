/*
  screen_ota.cpp — firmware update confirm screen.

  Shown when the manifest says a newer firmware exists (menu "Update" row or
  the BLE ota:start command; the check itself lives in main.cpp). Static
  content only — there is nothing to navigate, so both input schemes drive
  it through the existing screen plumbing with no new input code:

    crown short / breadboard long = confirm (schedule + reboot into OTA mode)
    crown long / BTN2 short       = abort (actions.otaCancel, back to menu)

  Lazy build + free on exit (auto_del), same heap discipline as the menu and
  lock screens. Entering from the menu frees the menu; cancelling rebuilds
  it (uiScreenMenuShow frees this screen on the way out).
*/

#include "ui_internal.h"
#include "../version.h"

namespace {

lv_obj_t* otaScr;
lv_obj_t* versionLabel;
lv_obj_t* sizeLabel;
lv_obj_t* updateBtn;

lv_obj_t* buildOtaScreen() {
  otaScr = lv_obj_create(nullptr);
  uiScene(otaScr, sky::Scene::LIST);

  lv_obj_align(uiIcon(otaScr, &icon_update), LV_ALIGN_TOP_MID, 0, 22);
  lv_obj_t* title = uiLabel(otaScr, &dm_sans_20, UI_COL_TEXT);
  lv_label_set_text(title, "Update ready");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 50);

  lv_obj_t* card = uiBox(otaScr, 200, 106);
  uiCard(card);
  lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 82);
  versionLabel = uiLabelBox(card, &dm_sans_16, UI_COL_INK, 184);
  lv_obj_align(versionLabel, LV_ALIGN_TOP_MID, 0, 8);
  sizeLabel = uiLabelBox(card, &dm_sans_12, UI_COL_INK_MUTED, 184);
  lv_obj_align(sizeLabel, LV_ALIGN_TOP_MID, 0, 31);
  updateBtn = uiButton(card, "Update now", 148);
  lv_obj_align(updateBtn, LV_ALIGN_BOTTOM_MID, 0, -8);

  uiSceneHint(otaScr, "update", "skip");

  return otaScr;
}

} // namespace

void uiScreenOtaShow(const char* newVersion, uint32_t size) {
  // Entered from the menu: free its widgets on the way out (auto_del), the
  // same discipline the create wheel applies to the portfolio list.
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (!otaScr) g_ui.otaScreen = buildOtaScreen();   // lazy build

  char buf[48];
  snprintf(buf, sizeof(buf), "%s  " LV_SYMBOL_RIGHT "  %s", FW_VERSION, newVersion);
  lv_label_set_text(versionLabel, buf);
  snprintf(buf, sizeof(buf), "%.1f MB, keep it powered",
           static_cast<double>(size) / 1048576.0);
  lv_label_set_text(sizeLabel, buf);

  lv_screen_load_anim(otaScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeMenu);
  if (freeMenu) uiScreenMenuFreed();
}

void uiScreenOtaFreed() {
  // The screen object was deleted via the exit transition's auto_del; only
  // the pointers need clearing.
  otaScr = nullptr;
  versionLabel = sizeLabel = updateBtn = nullptr;
  g_ui.otaScreen = nullptr;
}

bool uiScreenOtaActive() {
  return otaScr && lv_screen_active() == otaScr;
}

void uiScreenOtaConfirm() {
  if (!uiScreenOtaActive()) return;
  uiPress(updateBtn);
  // main.cpp schedules the update in NVS and reboots into OTA mode a
  // moment later (the loop flushes the "rebooting" overlay first).
  if (g_ui.actions.otaConfirm) g_ui.actions.otaConfirm();
}

void uiScreenOtaCancel() {
  if (!otaScr) return;
  if (g_ui.actions.otaCancel) g_ui.actions.otaCancel();   // BLE ota:status:idle
  uiScreenMenuShow();   // rebuilds the menu; it frees this screen (auto_del)
}
