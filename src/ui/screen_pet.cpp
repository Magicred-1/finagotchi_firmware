/*
  screen_pet.cpp — home screen: the live pet on its cloud.

  - name (or life stage) at the top, with the 12 growth steps along the bezel;
    the same dots run as a light while the device waits for the phone
  - the care clock under the name, one bar per day, as on the app and website
  - Wi-Fi and battery at the shoulders
  - streak / points / happiness on the cloud floor; new points count up and
    a "+n" floats off them
  - under them one line that takes turns: next buys, how to open the menu and
    how to pet it
  - a poked pet answers in a speech bubble, and a meal drops into its mouth
  - toasts on lv_layer_top, so they show over every screen

  At rest nothing covers the pet: text stays above it or on the floor below.
*/

#include "ui_internal.h"
#include "../feedback.h"

namespace {

constexpr int32_t LINE_W = 138;      // visible width at the bottom line
constexpr int8_t  LINE_HINT = -1;
constexpr int8_t  LINE_POKE = -2;
constexpr int8_t  LINE_CARE = -3;

// Care clock: seven bars, one per day left.
constexpr int32_t CARE_DAYS = 7;
constexpr int32_t DAY_SEC = 24 * 60 * 60;
constexpr int32_t CARE_BAR_W = 9, CARE_BAR_H = 4, CARE_GAP = 2;
constexpr int32_t CARE_W = CARE_DAYS * CARE_BAR_W + (CARE_DAYS - 1) * CARE_GAP;
constexpr int32_t CARE_Y = 44;   // clear of the name above and a crown below

#ifdef FINAGOTCHI_PCB_V1
const char* const MENU_HINT = "Turn the crown for more";
const char* const POKE_HINT = "Hold the crown to say hi";
#else
const char* const MENU_HINT = "Right button for more";
const char* const POKE_HINT = "Hold left to say hi";
#endif

lv_obj_t* petScr;
lv_obj_t* nameLabel;
lv_obj_t* wifiLabel;
lv_obj_t* battLabel;
bool battKnown = false;     // a board without a gauge never shows one
lv_obj_t* statLabel[3];      // streak, points, happiness
lv_obj_t* heartIcon;
lv_obj_t* line;
lv_timer_t* lineTimer;
lv_timer_t* sayTimer;   // running while the speech bubble is up
lv_obj_t* bubble;
lv_obj_t* bubbleText;
lv_obj_t* bubbleTail[2];
lv_obj_t* toast;
lv_obj_t* food;
lv_obj_t* careBars;
int32_t careSec = -1;        // seconds left on the care clock; -1 = unknown
int32_t careShownPx = -1;    // filled width last drawn
lv_timer_t* mealTimer;       // running until the pet has swallowed
char mealWords[24] = "";     // toasted after the meal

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
  lv_obj_set_style_bg_color(line, UI_COL_REWARD, 0);
  lv_obj_set_style_bg_opa(line, overdue ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_text_color(line, overdue ? UI_COL_ON_REWARD : UI_COL_INK_MUTED, 0);
}

void lineText(const char* text) {
  if (strcmp(lv_label_get_text(line), text) != 0) lv_label_set_text(line, text);
}

// "5 days left", then hours, then minutes, as the app words it.
void careWords(char* buf, size_t n) {
  const long sec = careSec < 0 ? 0 : careSec;
  const long count = sec >= DAY_SEC ? sec / DAY_SEC : sec >= 3600 ? sec / 3600 : sec / 60;
  const char* unit = sec >= DAY_SEC ? "day" : sec >= 3600 ? "hour" : "min";
  const bool plural = count != 1 && sec >= 3600;
  snprintf(buf, n, "Care: %ld %s%s left", count, unit, plural ? "s" : "");
}

void lineFill() {
  if (waiting) {
    lineStyle(false);
    lineText("Open the app to pair");
    return;
  }
  if (lineSlot == LINE_CARE && careSec >= 0) {
    char words[32];
    careWords(words, sizeof(words));
    lineStyle(careSec < DAY_SEC);
    lineText(words);
    return;
  }
  if (lineSlot < 0 || lineSlot >= g_ui.planCount) {
    lineStyle(false);
    lineText(lineSlot == LINE_POKE ? POKE_HINT : MENU_HINT);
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

// The care clock, the enabled plans, then the two hints, then around again.
void lineRotate(lv_timer_t*) {
  int8_t before = lineSlot;
  if (lineSlot == LINE_HINT) {
    lineSlot = LINE_POKE;
  } else if (lineSlot == LINE_POKE && careSec >= 0) {
    lineSlot = LINE_CARE;
  } else {
    int8_t next = lineSlot < 0 ? 0 : lineSlot + 1;
    while (next < g_ui.planCount && !g_ui.plans[next].enabled) next++;
    lineSlot = next < g_ui.planCount ? next : LINE_HINT;
  }
  lineFill();
  if (lineSlot != before && !waiting) uiPopIn(line, 6);
}

// --- speech bubble -----------------------------------------------------------------

constexpr int32_t BUBBLE_TEXT_W = 148;
constexpr int32_t BUBBLE_BOTTOM = 66;    // just over the pet's head

void careDraw(lv_event_t* e) {
  if (careSec < 0) return;
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_coords(lv_event_get_target_obj(e), &c);
  lv_draw_fill_dsc_t dsc;
  lv_draw_fill_dsc_init(&dsc);
  dsc.radius = 2;
  for (int32_t day = 0; day < CARE_DAYS; day++) {
    const int32_t x = c.x1 + day * (CARE_BAR_W + CARE_GAP);
    lv_area_t a = { x, c.y1, x + CARE_BAR_W - 1, c.y2 };
    dsc.color = UI_COL_CLOUD;
    dsc.opa = LV_OPA_30;
    lv_draw_fill(layer, &dsc, &a);
    int32_t fill = careShownPx - day * CARE_BAR_W;
    if (fill <= 0) continue;
    a.x2 = x + (fill > CARE_BAR_W ? CARE_BAR_W : fill) - 1;
    dsc.color = careSec < DAY_SEC ? UI_COL_REWARD : UI_COL_PRIMARY;
    dsc.opa = LV_OPA_COVER;
    lv_draw_fill(layer, &dsc, &a);
  }
}

// The bars step aside for a toast or a speech bubble.
void careShow(bool show) {
  lv_obj_set_hidden(careBars, !show || careSec < 0);
}

// A wide bubble reaches the shoulders, so Wi-Fi and battery step aside for it.
void shouldersShow(bool show) {
  lv_obj_set_hidden(wifiLabel, !show);
  lv_obj_set_hidden(battLabel, !show || !battKnown);
  careShow(show && !toast);
}

void bubbleHide() {
  shouldersShow(true);
  lv_obj_set_hidden(bubble, true);
  lv_obj_set_hidden(bubbleTail[0], true);
  lv_obj_set_hidden(bubbleTail[1], true);
  if (!toast) lv_obj_set_hidden(nameLabel, false);
}

void sayDone(lv_timer_t*) {
  sayTimer = nullptr;   // one-shot: LVGL deletes it after this call
  bubbleHide();
}

// Square steps make the tail: it matches the pixel clouds and needs no layer.
void bubbleBuild() {
  bubble = uiBox(petScr, 80, 26);
  lv_obj_set_style_bg_opa(bubble, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(bubble, 13, 0);
  bubbleText = uiLabel(bubble, &dm_sans_14, UI_COL_INK);
  lv_obj_set_style_text_align(bubbleText, LV_TEXT_ALIGN_CENTER, 0);
  for (uint8_t i = 0; i < 2; i++) {
    bubbleTail[i] = uiBox(petScr, i ? 4 : 10, 3);
    lv_obj_set_style_bg_opa(bubbleTail[i], LV_OPA_COVER, 0);
    lv_obj_set_pos(bubbleTail[i], 120 - (i ? 2 : 5), BUBBLE_BOTTOM + i * 3);
  }
  bubbleHide();
}

// --- meals -------------------------------------------------------------------------

void foodMove(void* o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(o), v); }

void foodGone() {
  if (!food) return;
  lv_anim_delete(food, foodMove);
  lv_obj_delete(food);
  food = nullptr;
}

// Steps through a meal: it's in at the bite, a crunch, then the news.
uint8_t mealBeat = 0;
void mealStep(lv_timer_t* t) {
  switch (mealBeat++) {
    case 0:   // FinagotchiPet::EAT_BITE
      foodGone();
      feedback::purr();
      lv_timer_set_period(t, 600);
      break;
    case 1:
      feedback::click();
      lv_timer_set_period(t, 800);
      break;
    default:  // done chewing: the last run, LVGL deletes the timer
      mealTimer = nullptr;
      g_ui.pet->poke(2, millis() / 1000.0f);   // hearts
      if (mealWords[0]) {
        uiScreenPetToast(mealWords, true);
        g_ui.pet->sparkleBurst(millis() / 1000.0f);
      } else {
        uiScreenPetSay("Yum!", false);
      }
  }
}

// --- toasts ------------------------------------------------------------------------

void toastMove(void* o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(o), v); }

void toastDone(lv_anim_t* a) {
  lv_obj_t* t = static_cast<lv_obj_t*>(a->var);
  if (t == toast) {
    toast = nullptr;
    if (lv_obj_is_hidden(bubble)) {
      lv_obj_set_hidden(nameLabel, false);
      careShow(true);
    }
  }
  lv_obj_delete_async(t);
}

void statSet(uint8_t i, const char* text) {
  if (strcmp(lv_label_get_text(statLabel[i]), text) == 0) return;
  lv_label_set_text(statLabel[i], text);
  uiNudge(statLabel[i], -3);
}

// --- new points -----------------------------------------------------------------

void countPoints(void*, int32_t v) {
  char val[12];
  uiFmtVal(static_cast<uint32_t>(v), val, sizeof(val));
  lv_label_set_text(statLabel[1], val);
}

void gainMove(void* o, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(o), v); }
void gainDone(lv_anim_t* a) { lv_obj_delete_async(static_cast<lv_obj_t*>(a->var)); }

// The total rolls up while "+n" rises off the star.
void pointsGained(uint32_t from, uint32_t to) {
  lv_anim_t count;
  lv_anim_init(&count);
  lv_anim_set_var(&count, statLabel[1]);
  lv_anim_set_values(&count, static_cast<int32_t>(from), static_cast<int32_t>(to));
  lv_anim_set_duration(&count, 700);
  lv_anim_set_path_cb(&count, lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&count, countPoints);
  lv_anim_start(&count);

  lv_obj_t* gain = uiLabel(petScr, &dm_sans_14, UI_COL_ON_REWARD);
  lv_obj_set_style_bg_color(gain, UI_COL_REWARD, 0);
  lv_obj_set_style_bg_opa(gain, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(gain, UI_RADIUS_PILL, 0);
  lv_obj_set_style_pad_hor(gain, 8, 0);
  lv_obj_set_style_pad_ver(gain, 1, 0);
  char val[12], buf[16];
  uiFmtVal(to - from, val, sizeof(val));
  snprintf(buf, sizeof(buf), "+%s", val);
  lv_label_set_text(gain, buf);
  lv_obj_set_pos(gain, 94, 164);

  lv_anim_t rise;
  lv_anim_init(&rise);
  lv_anim_set_var(&rise, gain);
  lv_anim_set_values(&rise, 164, 134);
  lv_anim_set_duration(&rise, 1100);
  lv_anim_set_path_cb(&rise, lv_anim_path_ease_out);
  lv_anim_set_exec_cb(&rise, gainMove);
  lv_anim_set_completed_cb(&rise, gainDone);
  lv_anim_start(&rise);
  uiNudge(heartIcon, -3);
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

  careBars = uiBox(petScr, CARE_W, CARE_BAR_H);
  lv_obj_set_pos(careBars, 120 - CARE_W / 2, CARE_Y);
  lv_obj_add_event_cb(careBars, careDraw, LV_EVENT_DRAW_MAIN, nullptr);
  lv_obj_set_hidden(careBars, true);

  bubbleBuild();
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
  // The first totals after a boot are just what was saved, not a gain.
  static uint32_t shownPoints = 0;
  static bool havePoints = false;
  if (havePoints && points > shownPoints) {
    pointsGained(shownPoints, points);
  } else if (!havePoints || points != shownPoints) {
    lv_anim_delete(statLabel[1], countPoints);
    uiFmtVal(points, val, sizeof(val));
    statSet(1, val);
  }
  shownPoints = points;
  havePoints = true;
  uint8_t happy = happiness > 100 ? 100 : happiness;
  snprintf(buf, sizeof(buf), "%u%%", static_cast<unsigned>(happy));
  statSet(2, buf);
  // An unhappy pet's heart loses its color.
  lv_obj_set_style_image_recolor(heartIcon, UI_COL_INK_MUTED, 0);
  lv_obj_set_style_image_recolor_opa(heartIcon, happy > 25 ? LV_OPA_TRANSP : LV_OPA_70, 0);
}

void uiScreenPetSetCare(int32_t secondsLeft) {
  // Called every loop pass, so only a visible change redraws.
  const int32_t sec = secondsLeft < 0 ? -1 : secondsLeft;
  if (sec == careSec) return;
  const int32_t full = CARE_DAYS * CARE_BAR_W;
  const int32_t px = sec < 0 ? -1 : static_cast<int32_t>(
      (static_cast<int64_t>(sec) * full + CARE_DAYS * DAY_SEC - 1) / (CARE_DAYS * DAY_SEC));
  const bool urgentChanged = (sec >= 0 && sec < DAY_SEC) != (careSec >= 0 && careSec < DAY_SEC);
  char before[32], after[32];
  careWords(before, sizeof(before));
  const bool known = (sec >= 0) != (careSec >= 0);
  careSec = sec;
  careWords(after, sizeof(after));
  if (known || px != careShownPx || urgentChanged) {
    careShownPx = px;
    careShow(!toast && lv_obj_is_hidden(bubble));
    lv_obj_invalidate(careBars);
  }
  if (lineSlot == LINE_CARE && (strcmp(before, after) != 0 || urgentChanged)) lineFill();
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
  battKnown = pct >= 0;
  lv_obj_set_hidden(battLabel, !battKnown || !lv_obj_is_hidden(bubble));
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
  careShow(false);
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

void uiScreenPetSay(const char* text, bool party) {
  if (sayTimer) lv_timer_delete(sayTimer);
  sayTimer = lv_timer_create(sayDone, 2200, nullptr);
  lv_timer_set_repeat_count(sayTimer, 1);

  lv_point_t size;
  lv_text_get_size(&size, text, &dm_sans_14, 0, 0, BUBBLE_TEXT_W, LV_TEXT_FLAG_NONE);
  lv_obj_set_width(bubbleText, size.x + 2);
  lv_label_set_text(bubbleText, text);
  lv_obj_set_size(bubble, size.x + 22, size.y + 8);
  lv_obj_set_pos(bubble, 120 - (size.x + 22) / 2, BUBBLE_BOTTOM - size.y - 8);
  lv_obj_center(bubbleText);

  const lv_color_t bg = party ? UI_COL_REWARD : UI_COL_CLOUD;
  lv_obj_set_style_bg_color(bubble, bg, 0);
  lv_obj_set_style_text_color(bubbleText, party ? UI_COL_ON_REWARD : UI_COL_INK, 0);
  lv_obj_set_hidden(nameLabel, true);
  shouldersShow(false);
  lv_obj_set_hidden(bubble, false);
  for (lv_obj_t* tail : bubbleTail) {
    lv_obj_set_style_bg_color(tail, bg, 0);
    lv_obj_set_hidden(tail, false);
  }
  uiPopIn(bubble, 8);
}

void uiScreenPetEats(const char* ticker, const char* after) {
  const float now = millis() / 1000.0f;
  // A buy that lands while something else is up: just the news. (A snack is
  // fed from the menu, which comes back to the pet right after.)
  if (after && lv_screen_active() != petScr) {
    uiScreenPetToast(after, true);
    g_ui.pet->sparkleBurst(now);
    return;
  }
  if (mealTimer) {
    if (after) uiScreenPetToast(after, true);
    return;
  }
  strlcpy(mealWords, after ? after : "", sizeof(mealWords));
  if (sayTimer) { lv_timer_delete(sayTimer); sayTimer = nullptr; bubbleHide(); }
  g_ui.pet->eat(now);

  const lv_image_dsc_t* logo = ticker ? uiTokenLogoDsc(ticker) : nullptr;
  const int32_t half = logo ? UI_TOKEN_LOGO / 2 : 12;
  foodGone();
  food = lv_image_create(petScr);
  lv_image_set_src(food, logo ? logo : &icon_feed);
  if (logo) lv_obj_set_style_radius(food, half, 0);
  // Falls to the mouth, which opens to meet it: each stage has it elsewhere.
  int mx, my;
  g_ui.pet->mouthPoint(mx, my);
  lv_obj_set_pos(food, UI_PET_X + mx - half, -2 * half);
  lv_anim_t fall;
  lv_anim_init(&fall);
  lv_anim_set_var(&fall, food);
  lv_anim_set_values(&fall, -2 * half, UI_PET_Y + my - half);
  lv_anim_set_duration(&fall, 650);
  lv_anim_set_delay(&fall, 300);
  lv_anim_set_early_apply(&fall, false);
  lv_anim_set_path_cb(&fall, lv_anim_path_ease_in);
  lv_anim_set_exec_cb(&fall, foodMove);
  lv_anim_start(&fall);

  mealBeat = 0;
  mealTimer = lv_timer_create(mealStep,
                              static_cast<uint32_t>(FinagotchiPet::EAT_BITE * 1000), nullptr);
  lv_timer_set_repeat_count(mealTimer, 3);
}

const char* uiScreenPetName() { return appPetName; }

void uiScreenPetPlansChanged() {
  if (lineSlot >= g_ui.planCount) lineSlot = LINE_HINT;
  if (lineSlot < 0 && g_ui.planCount > 0) lineSlot = 0;
  lineFill();
  lv_timer_reset(lineTimer);
}

void uiScreenPetTick() {
  lineFill();   // countdown text (1 s cadence; cheap when unchanged)
}
