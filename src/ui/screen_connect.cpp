/*
  screen_connect.cpp — app download + Wi-Fi provisioning status.

  The fixed iOS/Android links are pre-generated RGB565 images, so opening
  this screen needs no QR canvas or encoder allocation. They show at their own
  size, because scaling blurs the squares a phone has to read. Rotating switches
  platform, push starts a two-minute pairing window, long-press cancels, and
  the bottom row reports provisioning without ever displaying credentials.
*/

#include "ui_internal.h"
#include "qr_assets.h"

namespace {

lv_obj_t* connScr;
lv_obj_t* qr;
lv_obj_t* chipIos;
lv_obj_t* chipAndroid;
lv_obj_t* statusLabel;
bool tabIos = true;
char statusText[32] = "waiting for app";

lv_obj_t* chipMake(lv_obj_t* parent, const char* text, int32_t w) {
  lv_obj_t* chip = uiBox(parent, w, 22);
  lv_obj_set_style_radius(chip, UI_RADIUS_PILL, 0);
  lv_obj_set_style_bg_color(chip, UI_COL_CLOUD, 0);
  lv_obj_t* l = uiLabel(chip, &dm_sans_14, UI_COL_TEXT);
  lv_label_set_text(l, text);
  lv_obj_center(l);
  return chip;
}

void styleChip(lv_obj_t* chip, bool on) {
  lv_obj_set_style_bg_opa(chip, on ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_text_color(lv_obj_get_child(chip, 0), on ? UI_COL_INK : UI_COL_TEXT, 0);
}

void styleTabs() {
  styleChip(chipIos, tabIos);
  styleChip(chipAndroid, !tabIos);
}

// "pairing: 120 s" and friends come from main.cpp in lower case.
void statusFill() {
  if (!statusLabel) return;
  char buf[sizeof(statusText)];
  strlcpy(buf, statusText, sizeof(buf));
  if (buf[0] >= 'a' && buf[0] <= 'z') buf[0] -= 'a' - 'A';
  lv_label_set_text(statusLabel, buf);
  lv_obj_set_hidden(statusLabel, !buf[0]);   // no empty backing
}

lv_obj_t* buildConnectScreen() {
  connScr = lv_obj_create(nullptr);
  uiScene(connScr, sky::Scene::LIST);
  tabIos = true;

  chipIos = chipMake(connScr, "iOS", 44);
  chipAndroid = chipMake(connScr, "Android", 70);
  lv_obj_align(chipIos, LV_ALIGN_TOP_MID, -38, 14);
  lv_obj_align(chipAndroid, LV_ALIGN_TOP_MID, 24, 14);
  styleTabs();

  qr = lv_image_create(connScr);
  lv_image_set_src(qr, &qr_ios);
  lv_obj_set_style_radius(qr, 16, 0);   // the corners are empty margin
  lv_obj_align(qr, LV_ALIGN_TOP_MID, 0, 38);

  statusLabel = uiLabelBox(connScr, &dm_sans_14, UI_COL_TEXT, 170);
  lv_obj_align(statusLabel, LV_ALIGN_TOP_MID, 0, 179);
  uiOnSky(statusLabel);
  statusFill();

  uiSceneHint(connScr, "pair");

  return connScr;
}

} // namespace

void uiScreenConnectShow() {
  if (uiScreenConnectActive()) return;
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (freeMenu) uiScreenMenuShrink();
  if (!connScr) g_ui.connectScreen = buildConnectScreen();
  Serial0.printf("UI: Wi-Fi screen heap free=%u min=%u max_block=%u\n",
                 ESP.getFreeHeap(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());
  // Fade transitions need a large temporary opacity layer on ESP32-S3;
  // when that allocation fails the old menu shell stays visible and the QR
  // never appears. A transform-only slide needs no extra framebuffer.
  lv_screen_load_anim(connScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeMenu);
  if (freeMenu) uiScreenMenuFreed();
}

void uiScreenConnectToggle() {
  if (!connScr) return;
  tabIos = !tabIos;
  lv_image_set_src(qr, tabIos ? &qr_ios : &qr_android);
  styleTabs();
  uiNudge(tabIos ? chipIos : chipAndroid, -3);
}

void uiScreenConnectSetStatus(const char* text) {
  strlcpy(statusText, text, sizeof(statusText));
  statusFill();
}

void uiScreenConnectFreed() {
  connScr = nullptr;
  qr = nullptr;
  statusLabel = nullptr;
  chipIos = chipAndroid = nullptr;
  g_ui.connectScreen = nullptr;
}

bool uiScreenConnectActive() {
  return connScr && lv_screen_active() == connScr;
}
