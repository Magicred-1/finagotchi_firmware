/*
  screen_wallet.cpp — the owner's Solana address, ready to scan.

  A white card holds the address as a QR code; rotating or pushing flips it
  to the address in full, four short lines a person can read out. A halo
  breathes behind the card and three coins circle it. The QR is drawn by
  LVGL into a 1-bit buffer (about 2 KB). The screen is built when shown and
  freed when the menu comes back, like the other menu screens. The address
  comes from the app (BLE wallet:) or the cloud sync; until then the card
  says where to link one.
*/

#include "ui_internal.h"

namespace {

constexpr int32_t CARD = 150;           // QR card, square; 9 px quiet margin
constexpr int32_t QR = 132;             // 33 modules x 4 px for a 44-char address
constexpr int32_t CARD_Y = 20;
constexpr int32_t CX = 120;             // card center on the panel
constexpr int32_t CY = CARD_Y + CARD / 2;
constexpr int32_t ORBIT = 92;
constexpr uint32_t ORBIT_MS = 7000;
constexpr uint32_t FLIP_MS = 140;

lv_obj_t* scr;
lv_obj_t* halo;
lv_obj_t* card;
lv_obj_t* qr;          // front: QR code
lv_obj_t* back;        // back: address lines
lv_obj_t* lines[4];
lv_obj_t* empty;       // no address yet
lv_obj_t* emptyIcon;
lv_obj_t* chip;
lv_obj_t* chipText;
lv_obj_t* coin[3];
bool showingBack = false;
bool flipping = false;

bool hasWallet() { return g_ui.wallet[0] != 0; }

void shortAddress(char* out, size_t n) {
  const size_t len = strlen(g_ui.wallet);
  if (len <= 10) { strlcpy(out, g_ui.wallet, n); return; }
  snprintf(out, n, "%.4s...%s", g_ui.wallet, g_ui.wallet + len - 4);
}

void fillAddress() {
  if (!scr) return;
  const bool has = hasWallet();
  if (has) {
    lv_qrcode_update(qr, g_ui.wallet, strlen(g_ui.wallet));
    const size_t len = strlen(g_ui.wallet);
    const size_t per = (len + 3) / 4;
    for (uint8_t i = 0; i < 4; i++) {
      char part[16] = "";
      const size_t at = i * per;
      if (at < len) snprintf(part, sizeof(part), "%.*s", static_cast<int>(per), g_ui.wallet + at);
      lv_label_set_text(lines[i], part);
    }
    char s[16];
    shortAddress(s, sizeof(s));
    lv_label_set_text(chipText, s);
  } else {
    lv_label_set_text(chipText, "not linked");
    showingBack = false;
  }
  lv_obj_set_flag(qr, LV_OBJ_FLAG_HIDDEN, !has || showingBack);
  lv_obj_set_flag(back, LV_OBJ_FLAG_HIDDEN, !has || !showingBack);
  lv_obj_set_flag(empty, LV_OBJ_FLAG_HIDDEN, has);
  if (has) {
    uiSceneHintAction(scr, showingBack ? "show QR" : "show address");
  } else {
#ifdef FINAGOTCHI_PCB_V1
    uiSceneHintText(scr, "Link it in the app", "Hold to go back");
#else
    uiSceneHintText(scr, "Link it in the app", "Right to go back");
#endif
  }
}

// --- motion -------------------------------------------------------------------

void haloBreath(void* o, int32_t v) {
  lv_obj_t* obj = static_cast<lv_obj_t*>(o);
  lv_obj_set_style_transform_width(obj, v / 2, 0);
  lv_obj_set_style_transform_height(obj, v / 2, 0);
  lv_obj_set_style_border_opa(obj, static_cast<lv_opa_t>(60 + v * 14), 0);
}

void orbitStep(void* o, int32_t angle) {
  for (uint8_t i = 0; i < 3; i++) {
    if (!coin[i]) continue;
    const int32_t a = (angle + i * 120) % 360;
    const int32_t x = CX + ORBIT * lv_trigo_cos(a) / LV_TRIGO_SIN_MAX;
    const int32_t y = CY + ORBIT * lv_trigo_sin(a) / LV_TRIGO_SIN_MAX;
    const int32_t r = lv_obj_get_width(coin[i]) / 2;
    lv_obj_set_pos(coin[i], x - r, y - r);
  }
  (void)o;
}

void iconBob(void* o, int32_t v) {
  lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(o), v, 0);
}

void cardWidth(void* o, int32_t w) {
  lv_obj_t* obj = static_cast<lv_obj_t*>(o);
  lv_obj_set_width(obj, w);
  lv_obj_set_x(obj, (240 - w) / 2);
}

void startLoop(lv_obj_t* var, lv_anim_exec_xcb_t cb, int32_t from, int32_t to,
               uint32_t ms, bool pingPong, lv_anim_path_cb_t path) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, var);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  if (pingPong) lv_anim_set_playback_duration(&a, ms);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_set_path_cb(&a, path);
  lv_anim_set_exec_cb(&a, cb);
  lv_anim_start(&a);
}

// Second half of the flip: swap the faces at zero width, then open again.
void flipOpen(lv_anim_t*) {
  showingBack = !showingBack;
  fillAddress();
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, card);
  lv_anim_set_values(&a, 0, CARD);
  lv_anim_set_duration(&a, FLIP_MS + 80);
  lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
  lv_anim_set_exec_cb(&a, cardWidth);
  lv_anim_set_completed_cb(&a, [](lv_anim_t*) {
    flipping = false;
    if (showingBack)
      for (uint8_t i = 0; i < 4; i++) uiPopIn(lines[i], 6 + 3 * i);
  });
  lv_anim_start(&a);
}

lv_obj_t* coinMake(int32_t size, lv_color_t color) {
  lv_obj_t* c = uiBox(scr, size, size);
  lv_obj_set_style_radius(c, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(c, color, 0);
  lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(c, 2, 0);
  lv_obj_set_style_border_color(c, UI_COL_INK, 0);
  return c;
}

void build() {
  scr = lv_obj_create(nullptr);
  uiScene(scr, sky::Scene::LIST);
  showingBack = false;
  flipping = false;

  halo = uiBox(scr, CARD + 14, CARD + 14);
  lv_obj_set_style_radius(halo, UI_RADIUS_CARD + 6, 0);
  lv_obj_set_style_border_width(halo, 3, 0);
  lv_obj_set_style_border_color(halo, UI_COL_PRIMARY, 0);
  lv_obj_set_pos(halo, CX - (CARD + 14) / 2, CY - (CARD + 14) / 2);

  card = uiBox(scr, CARD, CARD);
  lv_obj_set_style_radius(card, UI_RADIUS_CARD, 0);
  lv_obj_set_style_bg_color(card, UI_COL_CLOUD, 0);
  lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
  lv_obj_set_style_clip_corner(card, false, 0);
  lv_obj_set_pos(card, CX - CARD / 2, CARD_Y);

  qr = lv_qrcode_create(card);
  lv_qrcode_set_quiet_zone(qr, false);   // the white card is the margin
  lv_qrcode_set_size(qr, QR);
  lv_qrcode_set_dark_color(qr, UI_COL_INK);
  lv_qrcode_set_light_color(qr, UI_COL_CLOUD);
  lv_obj_center(qr);

  back = uiBox(card, CARD, CARD);
  lv_obj_center(back);
  lv_obj_t* cap = uiLabel(back, &dm_sans_12, UI_COL_INK_MUTED);
  lv_label_set_text(cap, "Solana address");
  lv_obj_align(cap, LV_ALIGN_TOP_MID, 0, 16);
  for (uint8_t i = 0; i < 4; i++) {
    lines[i] = uiLabel(back, &dm_sans_16, UI_COL_INK);
    lv_obj_align(lines[i], LV_ALIGN_TOP_MID, 0, 38 + i * 23);
  }

  empty = uiBox(card, CARD, CARD);
  lv_obj_center(empty);
  emptyIcon = uiIcon(empty, &icon_wallet);
  lv_image_set_scale(emptyIcon, 512);   // 24 px drawing at 2x, still crisp blocks
  lv_obj_align(emptyIcon, LV_ALIGN_TOP_MID, 0, 30);
  lv_obj_t* e1 = uiLabel(empty, &dm_sans_16, UI_COL_INK);
  lv_label_set_text(e1, "No wallet yet");
  lv_obj_align(e1, LV_ALIGN_TOP_MID, 0, 82);
  lv_obj_t* e2 = uiLabel(empty, &dm_sans_12, UI_COL_INK_MUTED);
  lv_label_set_text(e2, "Open the Finagotchi app");
  lv_obj_align(e2, LV_ALIGN_TOP_MID, 0, 104);

  chip = uiBox(scr, 132, 26);
  lv_obj_set_style_radius(chip, UI_RADIUS_PILL, 0);
  lv_obj_set_style_bg_color(chip, UI_COL_BG, 0);
  lv_obj_set_style_bg_opa(chip, LV_OPA_60, 0);
  lv_obj_set_style_border_width(chip, 2, 0);
  lv_obj_set_style_border_color(chip, UI_COL_REWARD, 0);
  lv_obj_align(chip, LV_ALIGN_TOP_MID, 0, CARD_Y + CARD + 9);
  lv_obj_t* dot = uiBox(chip, 10, 10);
  lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(dot, UI_COL_REWARD, 0);
  lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
  lv_obj_align(dot, LV_ALIGN_LEFT_MID, 10, 0);
  chipText = uiLabelBox(chip, &dm_sans_14, UI_COL_TEXT, 100);
  lv_obj_align(chipText, LV_ALIGN_LEFT_MID, 24, 0);

  coin[0] = coinMake(12, UI_COL_REWARD);
  coin[1] = coinMake(9, lv_color_hex(0x35D7FF));
  coin[2] = coinMake(10, lv_color_hex(0xC4B5FD));

  uiSceneHint(scr, "show address");
  fillAddress();

  // Ambient motion: the halo breathes, coins circle, the empty icon bobs.
  startLoop(halo, haloBreath, 0, 10, 1400, true, lv_anim_path_ease_in_out);
  startLoop(coin[0], orbitStep, 0, 360, ORBIT_MS, false, lv_anim_path_linear);
  startLoop(emptyIcon, iconBob, 0, -6, 700, true, lv_anim_path_ease_in_out);
  orbitStep(nullptr, 0);

  uiPopIn(card, 18);
  uiPopIn(halo, 18);
  uiPopIn(chip, 24);
}

} // namespace

void uiScreenWalletShow() {
  if (uiScreenWalletActive()) return;
  const bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (freeMenu) uiScreenMenuShrink();
  if (!scr) { build(); g_ui.walletScreen = scr; }
  // Slide, not fade: a fade needs a full-screen layer the S3 heap may lack.
  lv_screen_load_anim(scr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeMenu);
  if (freeMenu) uiScreenMenuFreed();
}

void uiScreenWalletFlip() {
  if (!scr || flipping) return;
  if (!hasWallet()) { uiNudge(card, -6); return; }
  flipping = true;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, card);
  lv_anim_set_values(&a, CARD, 0);
  lv_anim_set_duration(&a, FLIP_MS);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_in);
  lv_anim_set_exec_cb(&a, cardWidth);
  lv_anim_set_completed_cb(&a, flipOpen);
  lv_anim_start(&a);
}

void uiScreenWalletRefresh() {
  if (!scr) return;
  fillAddress();
  uiPopIn(card, 10);
}

void uiScreenWalletFreed() {
  scr = halo = card = qr = back = empty = emptyIcon = chip = chipText = nullptr;
  for (auto& l : lines) l = nullptr;
  for (auto& c : coin) c = nullptr;
  g_ui.walletScreen = nullptr;
}

bool uiScreenWalletActive() {
  return scr && lv_screen_active() == scr;
}
