/*
  screen_create.cpp — "New plan": token, amount and frequency, one list each,
  then a summary. Composing works without the phone; only the final request
  needs it (Actions.createPlan shows a "connect the app" toast otherwise).

  Interaction (breadboard buttons / crown — same semantics):
    short / turn = next option (wraps; the crown also goes back)
    long / push  = take this option and go to the next list
    summary      = turning goes back to edit, confirm creates the plan
  Back steps to the previous list and leaves from the first one.
*/

#include "ui_internal.h"

namespace {

enum Page : uint8_t { PAGE_TOKEN, PAGE_AMOUNT, PAGE_FREQ, PAGE_SUMMARY };

// The app's ready-made amounts, in dollars. The app's device request carries
// SOL and turns it back into dollars, so they are converted on the way out.
const float AMOUNTS[] = { 10.0f, 20.0f, 50.0f, 100.0f };
constexpr uint8_t AMOUNT_COUNT = 4;
struct Freq { const char* name; const char* each; uint32_t sec; };
const Freq FREQS[] = {
  { "Daily", "every day", 86400 },
  { "Weekly", "every week", 604800 },
  { "Monthly", "every month", 2592000 },
};
constexpr uint8_t FREQ_COUNT = 3;

// Fallback list; main replaces it with the xStocks mint table tickers.
const char* const FALLBACK_TICKERS[] = { "SPYX", "GOOGLX", "HOODX" };
constexpr uint8_t MAX_OPTIONS = 13;   // == size of main's XSTOCK_MINTS table
const char* const* tickers = FALLBACK_TICKERS;
uint8_t tickerCount = 3;

constexpr int32_t ROW_W = 180;
constexpr int32_t ROW_H = 46;
constexpr int32_t ROW_GAP = 4;
constexpr int32_t ROW_PITCH = ROW_H + ROW_GAP;

lv_obj_t* createScr;
lv_obj_t* title;
lv_obj_t* picked;                  // what's chosen so far
lv_obj_t* list;
lv_obj_t* opt[MAX_OPTIONS];
lv_obj_t* optImage[MAX_OPTIONS];   // token logo or pixel icon
lv_obj_t* optText[MAX_OPTIONS];

lv_obj_t* summary;
lv_obj_t* sumAmount;
lv_obj_t* sumPlan;
lv_obj_t* createBtn;

uint8_t page = PAGE_TOKEN;
uint8_t optCount = 0;
uint8_t tokenIdx = 0, amountIdx = 1, freqIdx = 0;

lv_obj_t* focused() { return lv_group_get_focused(g_ui.group); }

uint8_t indexOf(lv_obj_t* obj) {
  return static_cast<uint8_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(obj)));
}

void rowFocused(lv_event_t* e) {
  lv_obj_t* target = lv_event_get_target_obj(e);
  uint8_t i = indexOf(target);
  lv_obj_scroll_to_y(list, static_cast<int32_t>(i) * ROW_PITCH, LV_ANIM_ON);
  lv_obj_set_style_text_color(optText[i], UI_COL_INK, 0);
  uiBubbleFocus(target, true);
  uiSceneDots(createScr, UiDots::Right, optCount, i);
}

void rowDefocused(lv_event_t* e) {
  lv_obj_t* target = lv_event_get_target_obj(e);
  lv_obj_set_style_text_color(optText[indexOf(target)], UI_COL_TEXT, 0);
  uiBubbleFocus(target, false);
}

void fillOptions() {
  for (uint8_t i = 0; i < MAX_OPTIONS; i++) {
    lv_obj_set_hidden(opt[i], i >= optCount);
    if (i >= optCount) continue;
    const lv_image_dsc_t* image = &icon_calendar;
    char buf[16];
    if (page == PAGE_TOKEN) {
      image = uiTokenLogoDsc(tickers[i]);
      strlcpy(buf, tickers[i], sizeof(buf));
    } else if (page == PAGE_AMOUNT) {
      image = &icon_coins;
      snprintf(buf, sizeof(buf), "$%.0f", static_cast<double>(AMOUNTS[i]));
    } else {
      strlcpy(buf, FREQS[i].name, sizeof(buf));
    }
    bool logo = page == PAGE_TOKEN && image;
    if (!image) image = &icon_coins;         // a ticker we ship no logo for
    lv_image_set_src(optImage[i], image);
    lv_obj_set_style_radius(optImage[i], logo ? UI_TOKEN_LOGO / 2 : 0, 0);
    lv_obj_align(optImage[i], LV_ALIGN_LEFT_MID, logo ? 15 : 21, 0);
    lv_label_set_text(optText[i], buf);
  }

  uint8_t selected = page == PAGE_TOKEN ? tokenIdx
                   : page == PAGE_AMOUNT ? amountIdx : freqIdx;
  uiGroupSet(opt, optCount, false);
  lv_group_focus_obj(opt[selected]);
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, static_cast<int32_t>(selected) * ROW_PITCH, LV_ANIM_OFF);
}

void showPage(uint8_t p) {
  page = p;
  bool done = page == PAGE_SUMMARY;
  lv_obj_set_hidden(list, done);
  lv_obj_set_hidden(summary, !done);

  static const char* const TITLES[] = { "What to eat?", "How much?", "How often?", "Meal plan" };
  lv_label_set_text(title, TITLES[page]);
  char buf[40] = "";
  if (page == PAGE_AMOUNT) snprintf(buf, sizeof(buf), "each meal of %s", tickers[tokenIdx]);
  else if (page == PAGE_FREQ)
    snprintf(buf, sizeof(buf), "$%.0f of %s", static_cast<double>(AMOUNTS[amountIdx]), tickers[tokenIdx]);
  else if (page == PAGE_TOKEN) strlcpy(buf, "Step 1 of 3", sizeof(buf));
  lv_label_set_text(picked, buf);

  if (done) {
    snprintf(buf, sizeof(buf), "$%.0f", static_cast<double>(AMOUNTS[amountIdx]));
    lv_label_set_text(sumAmount, buf);
    snprintf(buf, sizeof(buf), "of %s %s", tickers[tokenIdx], FREQS[freqIdx].each);
    lv_label_set_text(sumPlan, buf);
    uiSceneDots(createScr, UiDots::Right, 0, 0);
    uiSceneHintAction(createScr, "send it");
    uiGroupSet(&createBtn, 1, false);
    uiPopIn(summary);
    return;
  }

  optCount = (page == PAGE_TOKEN) ? tickerCount
           : (page == PAGE_AMOUNT) ? AMOUNT_COUNT : FREQ_COUNT;
  uiSceneHintAction(createScr, "pick it");
  fillOptions();
}

void confirmFocused() {
  lv_obj_t* f = focused();
  if (!f) return;
  uiPress(f);
  if (f == createBtn) {
    if (g_ui.solUsd <= 0.0f) {   // the app sends the rate when it connects
      ui::enqueueToast("open the app first");
      return;
    }
    if (g_ui.actions.createPlan &&
        g_ui.actions.createPlan(tickers[tokenIdx], AMOUNTS[amountIdx] / g_ui.solUsd,
                                FREQS[freqIdx].sec)) {
      uiScreenDcaShow();         // request is out: back to the portfolio
    }
    return;
  }
  uint8_t idx = indexOf(f);
  if (page == PAGE_TOKEN) tokenIdx = idx;
  else if (page == PAGE_AMOUNT) amountIdx = idx;
  else if (page == PAGE_FREQ) freqIdx = idx;
  showPage(page + 1);
}

// The widgets are allocated on first show and freed on exit — eager creation
// in ui::begin() exhausted the boot heap. The ticker array is owned by
// main.cpp (static lifetime), so a rebuild always reflects it.
void buildCreateScreen() {
  createScr = lv_obj_create(nullptr);
  uiScene(createScr, sky::Scene::LIST);

  title = uiLabel(createScr, &dm_sans_16, UI_COL_TEXT);
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 11);
  picked = uiLabelBox(createScr, &dm_sans_12, UI_COL_MUTED, 150);
  lv_obj_align(picked, LV_ALIGN_TOP_MID, 0, 32);

  list = uiBubbleList(createScr, ROW_W + 8, 3 * ROW_H + 2 * ROW_GAP, ROW_GAP);
  lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 51);
  lv_obj_set_style_pad_ver(list, ROW_PITCH, 0);
  for (uint8_t i = 0; i < MAX_OPTIONS; i++) {
    opt[i] = uiBubble(list, ROW_W, ROW_H);
    lv_obj_set_user_data(opt[i], reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    lv_obj_add_event_cb(opt[i], rowFocused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(opt[i], rowDefocused, LV_EVENT_DEFOCUSED, nullptr);
    optImage[i] = uiTokenLogo(opt[i]);
    optText[i] = uiLabelBox(opt[i], &dm_sans_16, UI_COL_TEXT, 100, LV_TEXT_ALIGN_LEFT);
    lv_obj_align(optText[i], LV_ALIGN_LEFT_MID, 62, 0);
  }

  summary = uiBox(createScr, 196, 140);
  uiCard(summary);
  lv_obj_align(summary, LV_ALIGN_TOP_MID, 0, 46);
  sumAmount = uiLabel(summary, &dm_sans_28, UI_COL_INK);
  lv_obj_align(sumAmount, LV_ALIGN_TOP_MID, 0, 4);
  sumPlan = uiLabelBox(summary, &dm_sans_14, UI_COL_INK_MUTED, 180);
  lv_obj_align(sumPlan, LV_ALIGN_TOP_MID, 0, 39);
  createBtn = uiButton(summary, "Send to app", 148);
  lv_obj_align(createBtn, LV_ALIGN_TOP_MID, 0, 64);
  lv_obj_t* note = uiLabel(summary, &dm_sans_12, UI_COL_INK_MUTED);
  lv_label_set_text(note, "Not financial advice");
  lv_obj_align(note, LV_ALIGN_TOP_MID, 0, 107);

  uiSceneHint(createScr, "pick it");
}

} // namespace

void uiScreenCreateSetTickers(const char* const* list, uint8_t n) {
  // Only caches — the builder reads this on first show.
  if (!list || n == 0) return;
  tickers = list;
  tickerCount = n > MAX_OPTIONS ? MAX_OPTIONS : n;
  if (tokenIdx >= tickerCount) tokenIdx = 0;
}

void uiScreenCreateShow() {
  Serial.printf("Create: heap free before build %u\n", ESP.getFreeHeap());
  uiScreenDcaReleaseDetail();
  // Free the portfolio's card column BEFORE building the lists: two full
  // screens never coexist (the shell stays up for the exit animation, then
  // auto_del takes it).
  bool freeDca = uiScreenDcaOnList();
  if (freeDca) uiScreenDcaShrinkList();
  if (!createScr) { buildCreateScreen(); g_ui.createScreen = createScr; }
  showPage(PAGE_TOKEN);
  lv_screen_load_anim(createScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeDca);
  if (freeDca) uiScreenDcaListFreed();
  Serial.printf("Create: ready, heap free %u\n", ESP.getFreeHeap());
}

void uiScreenCreateFreed() {
  // The screen object was deleted via the exit transition's auto_del;
  // only the pointers need clearing. Selections and tickers stay cached.
  createScr = nullptr;
  g_ui.createScreen = nullptr;
}

void uiScreenCreateShrink() {
  // Free the lists but keep the screen shell: the portfolio rebuilds BEFORE
  // this shell is auto-deleted by the return transition, and the two full
  // screens never coexist (heap peak discipline).
  if (!createScr) return;
  uiGroupSet(nullptr, 0, false);   // no dangling focused objects
  lv_obj_delete(list);
  lv_obj_delete(summary);
  list = summary = sumAmount = sumPlan = createBtn = nullptr;
}

// Short press / crown CW = navigate.
void uiScreenCreateFocusAdvance() {
  if (!createScr) return;
  if (page == PAGE_SUMMARY) {
    showPage(PAGE_TOKEN);   // back to edit, from the top
    return;
  }
  lv_obj_t* f = focused();
  // Wraps at the end back to the first (wheel behavior).
  if (!f || f == opt[optCount - 1]) lv_group_focus_obj(opt[0]);
  else lv_group_focus_next(g_ui.group);
}

// Crown CCW (PCB v1) = previous option, wrapping at the top back to the last.
// On the summary it steps back one list instead, like uiScreenCreateBack.
void uiScreenCreateFocusPrev() {
  if (!createScr) return;
  if (page == PAGE_SUMMARY) {
    showPage(page - 1);
    return;
  }
  lv_obj_t* f = focused();
  if (!f || f == opt[0]) lv_group_focus_obj(opt[optCount - 1]);
  else lv_group_focus_prev(g_ui.group);
}

// Long press / crown push = take the option / create the plan.
void uiScreenCreateActivate(float nowSec) {
  if (!createScr) return;
  (void)nowSec;
  confirmFocused();
}

// Back = one step back; from the first list it returns to the portfolio.
void uiScreenCreateBack() {
  if (!createScr) return;
  if (page > PAGE_TOKEN) showPage(page - 1);
  else uiScreenDcaShow();
}
