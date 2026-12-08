/*
  screen_pet.cpp — home screen: the live pet on its cloud.

  - name (or life stage) at the top, with the 12 growth steps along the bezel;
    the same dots run as a light while the device waits for the phone
  - Wi-Fi and battery at the shoulders
  - streak / points / happiness on the cloud floor
  - under them one line that takes turns: next buys, then how to open the menu
  - toasts on lv_layer_top, so they show over every screen

  Nothing covers the pet: all text stays above it or on the floor below.
*/

#include "ui_internal.h"

namespace {

constexpr int32_t LINE_W = 138;      // visible width at the bottom line
constexpr int8_t  LINE_HINT = -1;

#ifdef FINAGOTCHI_PCB_V1
const char* const MENU_HINT = "Turn the crown for more";
#else
const char* const MENU_HINT = "Right button for more";
#endif

lv_obj_t* petScr;
lv_obj_t* nameLabel;
lv_obj_t* wifiLabel;
lv_obj_t* battLabel;
lv_obj_t* statLabel[3];      // streak, points, happiness
lv_obj_t* heartIcon;
lv_obj_t* line;
lv_timer_t* lineTimer;
lv_obj_t* toast;

int8_t  lineSlot = LINE_HINT;        // plan shown in the bottom line
uint8_t petSubStage = 1;
bool    petConnected = false;
bool    waiting = false;
char    appPetName[97] = "Finagotchi";

void nameFill() {
  const char* name = petConnected ? appPetName : uiStageName(petSubStage);
  // Long names drop a size, so "Accumu-whale" fits between the dots.
  lv_point_t size;
  lv_text_get_size(&size, name, &dm_sans_16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  lv_obj_set_style_text_font(nameLabel, size.x > 90 ? &dm_sans_14 : &dm_sans_16, 0);
  lv_label_set_text(nameLabel, name);
  uint8_t step = petSubStage < 1 ? 1 : (petSubStage > 12 ? 12 : petSubStage);
  uiSceneDots(petScr, UiDots::Top, 12, step - 1, true);
}

// --- bottom line -----------------------------------------------------------------

void lineStyle(bool overdue) {
  lv_obj_set_style_bg_opa(line, overdue ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_text_color(line, overdue ? UI_COL_ON_REWARD : UI_COL_INK_MUTED, 0);
}

void lineText(const char* text) {
  if (strcmp(lv_label_get_text(line), text) != 0) lv_label_set_text(line, text);
}

void lineFill() {
  if (waiting) {
    lineStyle(false);
    lineText("Open the app to pair");
    return;
  }
  if (lineSlot == LINE_HINT || lineSlot >= g_ui.planCount) {
    lineStyle(false);
    lineText(MENU_HINT);
    return;
  }
  const DcaPlan& p = g_ui.plans[lineSlot];
  bool overdue = uiPlanOverdue(static_cast<uint8_t>(lineSlot));
  char amount[16], when[16], buf[48];
  uiFmtAmount(p, amount, sizeof(amount));
  char* cents = strstr(amount, ".00");
  if (cents && !cents[3]) *cents = 0;        // "$5.00" -> "$5"
  if (uiPlanPaused(p)) strlcpy(when, "paused", sizeof(when));
  else uiFmtCountdown(p.nextBuyEpoch, g_ui.epoch, when, sizeof(when));

  snprintf(buf, sizeof(buf), "%s %s %s", p.ticker, amount, when);
  lv_point_t size;
  lv_text_get_size(&size, buf, &dm_sans_12, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
  if (size.x > LINE_W - 16) snprintf(buf, sizeof(buf), "%s %s", p.ticker, when);
  lineStyle(overdue);
  lineText(buf);
}

// Next enabled plan, then the menu hint, then around again.
void lineRotate(lv_timer_t*) {
  int8_t before = lineSlot;
  int8_t next = lineSlot + 1;
  while (next < g_ui.planCount && !g_ui.plans[next].enabled) next++;
  lineSlot = next < g_ui.planCount ? next : LINE_HINT;
  lineFill();
  if (lineSlot != before && !waiting) uiPopIn(line, 6);
}

// --- toasts ------------------------------------------------------------------------

void toastMove(void* o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(o), v); }

void toastDone(lv_anim_t* a) {
  lv_obj_t* t = static_cast<lv_obj_t*>(a->var);
  if (t == toast) {
    toast = nullptr;
    lv_obj_set_hidden(nameLabel, false);
  }
  lv_obj_delete_async(t);
}

void statSet(uint8_t i, const char* text) {
  if (strcmp(lv_label_get_text(statLabel[i]), text) == 0) return;
  lv_label_set_text(statLabel[i], text);
  uiNudge(statLabel[i], -3);
}

} // namespace

lv_obj_t* uiScreenPetCreate() {
  petScr = lv_obj_create(nullptr);
  uiScene(petScr, sky::Scene::STAGE);
  uiScenePet(petScr);

  nameLabel = uiLabelBox(petScr, &dm_sans_16, UI_COL_TEXT, 112);
  lv_obj_align(nameLabel, LV_ALIGN_TOP_MID, 0, 23);

  wifiLabel = uiLabel(petScr, &dm_sans_14, UI_COL_PRIMARY);
  lv_label_set_text(wifiLabel, LV_SYMBOL_WIFI);
  lv_obj_align(wifiLabel, LV_ALIGN_TOP_LEFT, 38, 44);
  lv_obj_set_style_text_opa(wifiLabel, LV_OPA_40, 0);

  battLabel = uiLabelBox(petScr, &dm_sans_12, UI_COL_TEXT, 50, LV_TEXT_ALIGN_RIGHT);
  lv_obj_align(battLabel, LV_ALIGN_TOP_RIGHT, -34, 45);
  lv_obj_set_hidden(battLabel, true);

  const lv_image_dsc_t* icons[3] = { &icon_flame, &icon_star, &icon_heart };
  const int32_t iconX[3] = { 30, 92, 152 };
  for (uint8_t i = 0; i < 3; i++) {
    lv_obj_t* icon = uiIcon(petScr, icons[i]);
    lv_obj_set_pos(icon, iconX[i], 184);
    if (i == 2) heartIcon = icon;
    statLabel[i] = uiLabelBox(petScr, &dm_sans_14, UI_COL_INK, 42, LV_TEXT_ALIGN_LEFT);
    lv_obj_set_pos(statLabel[i], iconX[i] + 19, 183);
  }
  lv_label_set_text(statLabel[0], "0d");
  lv_label_set_text(statLabel[1], "0");
  lv_label_set_text(statLabel[2], "50%");

  line = uiLabel(petScr, &dm_sans_12, UI_COL_INK_MUTED);
  lv_obj_set_style_bg_color(line, UI_COL_REWARD, 0);
  lv_obj_set_style_radius(line, UI_RADIUS_PILL, 0);
  lv_obj_set_style_pad_hor(line, 8, 0);
  lv_obj_set_style_pad_ver(line, 1, 0);
  lv_obj_align(line, LV_ALIGN_TOP_MID, 0, 205);

  nameFill();
  lineFill();
  lineTimer = lv_timer_create(lineRotate, 4000, nullptr);
  return petScr;
}

void uiScreenPetSyncWait(bool on) {
  waiting = on;
  uiSceneDotsChase(petScr, on);
  lineFill();
}

void uiScreenPetSetStats(uint32_t streakDays, uint32_t points, uint8_t happiness) {
  char val[12], buf[20];
  uiFmtVal(streakDays, val, sizeof(val));
  snprintf(buf, sizeof(buf), "%sd", val);
  statSet(0, buf);
  uiFmtVal(points, val, sizeof(val));
  statSet(1, val);
  uint8_t happy = happiness > 100 ? 100 : happiness;
  snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(happy));
  statSet(2, buf);
  // An unhappy pet's heart loses its color.
  lv_obj_set_style_image_recolor(heartIcon, UI_COL_INK_MUTED, 0);
  lv_obj_set_style_image_recolor_opa(heartIcon, happy > 25 ? LV_OPA_TRANSP : LV_OPA_70, 0);
}

void uiScreenPetSetSubStage(uint8_t subStage) {
  petSubStage = subStage;
  nameFill();
}

void uiScreenPetSetName(const char* name) {
  if (!name) return;
  size_t out = 0;
  while (*name && out < sizeof(appPetName) - 1) {
    uint8_t c = static_cast<uint8_t>(*name++);
    if (c < 32 || c == 127) continue;
    appPetName[out++] = static_cast<char>(c);
  }
  appPetName[out] = 0;
  if (!appPetName[0]) strlcpy(appPetName, "Finagotchi", sizeof(appPetName));
  nameFill();
}

void uiScreenPetSetConnected(bool connected) {
  petConnected = connected;
  nameFill();
}

void uiScreenPetSetWifiOnline(bool online) {
  lv_obj_set_style_text_opa(wifiLabel, online ? LV_OPA_COVER : LV_OPA_40, 0);
}

void uiScreenPetSetBattery(int pct) {
  lv_obj_set_hidden(battLabel, pct < 0);
  if (pct < 0) return;
  pct = pct > 100 ? 100 : pct;
  const char* sym = pct > 75 ? LV_SYMBOL_BATTERY_FULL :
                    pct > 50 ? LV_SYMBOL_BATTERY_3 :
                    pct > 25 ? LV_SYMBOL_BATTERY_2 : LV_SYMBOL_BATTERY_1;
  char buf[16];
  snprintf(buf, sizeof(buf), "%d %s", pct, sym);
  lv_label_set_text(battLabel, buf);
  lv_obj_set_style_text_color(battLabel, pct > 25 ? UI_COL_TEXT : UI_COL_REWARD, 0);
}

void uiScreenPetToast(const char* text, bool reward) {
  if (toast) {   // a new message replaces the old one instead of covering it
    lv_anim_delete(toast, toastMove);
    lv_obj_delete(toast);
  }
  char msg[96];
  snprintf(msg, sizeof(msg), "%s", text);
  if (msg[0] >= 'a' && msg[0] <= 'z') msg[0] -= 'a' - 'A';

  lv_obj_set_hidden(nameLabel, true);   // the toast lands over its lower half
  toast = uiLabel(lv_layer_top(), &dm_sans_14, reward ? UI_COL_ON_REWARD : UI_COL_INK);
  lv_obj_set_style_bg_color(toast, reward ? UI_COL_REWARD : UI_COL_CLOUD, 0);
  lv_obj_set_style_bg_opa(toast, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(toast, 3, 0);
  lv_obj_set_style_border_color(toast, reward ? UI_COL_CLOUD : UI_COL_PRIMARY, 0);
  lv_obj_set_style_radius(toast, UI_RADIUS_PILL, 0);
  lv_obj_set_style_pad_hor(toast, 14, 0);
  lv_obj_set_style_pad_ver(toast, 6, 0);
  lv_obj_set_style_text_align(toast, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_max_width(toast, 184, 0);
  lv_label_set_long_mode(toast, LV_LABEL_LONG_DOT);
  lv_label_set_text(toast, msg);
  lv_obj_align(toast, LV_ALIGN_TOP_MID, 0, -44);

  // Drops in from the top with a bounce, then leaves the same way. Position
  // only: an opacity fade needs a layer buffer this device never has free.
  lv_anim_t in;
  lv_anim_init(&in);
  lv_anim_set_var(&in, toast);
  lv_anim_set_values(&in, -44, 38);
  lv_anim_set_duration(&in, 420);
  lv_anim_set_path_cb(&in, lv_anim_path_overshoot);
  lv_anim_set_exec_cb(&in, toastMove);
  lv_anim_start(&in);

  lv_anim_t out;
  lv_anim_init(&out);
  lv_anim_set_var(&out, toast);
  lv_anim_set_values(&out, 38, -44);
  lv_anim_set_duration(&out, 260);
  lv_anim_set_delay(&out, 2200);
  lv_anim_set_early_apply(&out, false);
  lv_anim_set_path_cb(&out, lv_anim_path_ease_in);
  lv_anim_set_exec_cb(&out, toastMove);
  lv_anim_set_completed_cb(&out, toastDone);
  lv_anim_start(&out);
}

void uiScreenPetPlansChanged() {
  if (lineSlot >= g_ui.planCount) lineSlot = LINE_HINT;
  if (lineSlot == LINE_HINT && g_ui.planCount > 0) lineSlot = 0;
  lineFill();
  lv_timer_reset(lineTimer);
}

void uiScreenPetTick() {
  lineFill();   // countdown text (1 s cadence; cheap when unchanged)
}
