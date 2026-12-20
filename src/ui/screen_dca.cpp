/*
  screen_dca.cpp — portfolio:
  - total value of all plans (sum of holdings x price_usd) with the SOL
    equivalent when the SOL/USD rate is known (BLE solusd: / NVS / price feed)
  - one bubble per plan, two on screen at a time: logo, ticker, value, next
    buy and amount; a late buy is marked yellow
  - confirm opens the detail view, where confirm pauses or resumes the plan
  - the menu's Units row selects USD or SOL for every amount

  Heap discipline: the list screen is built LAZILY on first show and freed
  on exit (auto_del), like the menu and create screens. Transitions never
  hold two screens' widgets at once: entering the create wheel first frees
  the card column (uiScreenDcaShrinkList), and returning from it frees the
  drum before this list rebuilds (uiScreenCreateShrink). Every
  widget-touching entry point guards on listScr being non-null.
*/

#include "ui_internal.h"
#include "../token_logos.h"

namespace {

// --- token logos ---------------------------------------------------------------
// The token_logos.h arrays hold NATIVE (little-endian) RGB565 — verified
// against the source PNGs. LVGL renders into a big-endian (SWAPPED) draw
// buffer for the panel, so native descriptors let the blend unit do the
// byte swap. (Marking them SWAPPED would push bytes verbatim and swap the
// colors on the panel.)

// The middle of each 48 px picture: the mark without its notched frame.
constexpr int32_t CROP = (TOKEN_LOGO_SIZE - UI_TOKEN_LOGO) / 2;

struct LogoDsc { const char* ticker; lv_image_dsc_t dsc; };
LogoDsc logos[TOKEN_LOGO_COUNT];
bool logosBuilt = false;

void buildLogos() {
  if (logosBuilt) return;
  logosBuilt = true;
  for (size_t i = 0; i < TOKEN_LOGO_COUNT; i++) {
    logos[i].ticker = TOKEN_LOGOS[i].ticker;
    lv_image_dsc_t& d = logos[i].dsc;
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_RGB565;
    d.header.flags = 0;
    d.header.w = UI_TOKEN_LOGO;
    d.header.h = UI_TOKEN_LOGO;
    d.header.stride = TOKEN_LOGO_SIZE * 2;   // rows of the full picture
    d.header.reserved_2 = 0;
    d.data_size = UI_TOKEN_LOGO * TOKEN_LOGO_SIZE * 2;
    d.data = reinterpret_cast<const uint8_t*>(
        TOKEN_LOGOS[i].data + CROP * TOKEN_LOGO_SIZE + CROP);
  }
}

const lv_image_dsc_t* logoFor(const char* ticker) {
  buildLogos();
  for (size_t i = 0; i < TOKEN_LOGO_COUNT; i++)
    if (strcmp(ticker, logos[i].ticker) == 0) return &logos[i].dsc;
  return nullptr;
}

} // namespace

// Shared with the create-plan wheel (screen_create.cpp): logo descriptor
// for a ticker, nullptr when unknown (caller falls back to a monogram).
const lv_image_dsc_t* uiTokenLogoDsc(const char* ticker) {
  return logoFor(ticker);
}

// Drawn 1:1, because LVGL only rounds images it doesn't scale.
lv_obj_t* uiTokenLogo(lv_obj_t* parent) {
  lv_obj_t* img = lv_image_create(parent);
  lv_obj_set_style_radius(img, UI_TOKEN_LOGO / 2, 0);
  return img;
}

namespace {

// Monogram-chip color for tickers without a logo: brand colors for the
// tokens the app lists, otherwise a deterministic djb2-hashed hue (ported
// from the old pet.cpp chrome).
void hsv2rgb(float h, float s, float v, uint8_t& r, uint8_t& g, uint8_t& b) {
  float c = v * s;
  float x = c * (1.0f - fabsf(fmodf(h * 6.0f, 2.0f) - 1.0f));
  float m = v - c;
  float rr, gg, bb;
  int seg = static_cast<int>(h * 6.0f) % 6;
  switch (seg) {
    case 0: rr = c; gg = x; bb = 0; break;
    case 1: rr = x; gg = c; bb = 0; break;
    case 2: rr = 0; gg = c; bb = x; break;
    case 3: rr = 0; gg = x; bb = c; break;
    case 4: rr = x; gg = 0; bb = c; break;
    default: rr = c; gg = 0; bb = x; break;
  }
  r = static_cast<uint8_t>((rr + m) * 255.0f);
  g = static_cast<uint8_t>((gg + m) * 255.0f);
  b = static_cast<uint8_t>((bb + m) * 255.0f);
}

lv_color_t tokenColor(const char* ticker) {
  struct Known { const char* sym; uint8_t r, g, b; };
  static const Known KNOWN[] = {
    // native / DeFi
    { "SOL",  153,  69, 255 },
    { "USDC",  39, 117, 202 },
    { "BONK", 253, 186,  39 },
    { "JUP",    0, 194, 139 },
    { "WIF",  124,  58, 237 },
    // xStocks
    { "SPYX",  225,  60,  57 },   // SPYx  — State Street red
    { "GOOGLX", 66, 133, 244 },   // GOOGLx — Google blue
    { "AAPLX", 162, 170, 173 },   // AAPLx — Apple silver
    { "TSLAX", 232,  33,  39 },   // TSLAx — Tesla red
    { "NVDAX", 118, 185,   0 },   // NVDAx — NVIDIA green
    { "METAX",   0, 129, 251 },   // METAx — Meta blue
    { "MSFTX",   0, 164, 239 },   // MSFTx — Microsoft blue
    { "AMZNX", 255, 153,   0 },   // AMZNx — Amazon orange
    { "MSTRX", 247, 147,  26 },   // MSTRx — Strategy orange
    { "CRCLX",  41,  98, 255 },   // CRCLx — Circle blue
    { "NFLXX", 229,   9,  20 },   // NFLXx — Netflix red
    { "COINX",   0,  82, 255 },   // COINx — Coinbase blue
    { "HOODX",   0, 200,   5 },   // HOODx — Robinhood green
  };
  for (const auto& k : KNOWN)
    if (strcmp(ticker, k.sym) == 0) return lv_color_make(k.r, k.g, k.b);
  uint32_t h = 5381;
  for (const char* c = ticker; *c; c++) h = h * 33 + static_cast<uint8_t>(*c);
  uint8_t r, g, b;
  hsv2rgb(static_cast<float>(h % 360) / 360.0f, 0.65f, 0.85f, r, g, b);
  return lv_color_make(r, g, b);
}

// --- widgets -----------------------------------------------------------------

lv_obj_t* listScr;                 // nullptr while freed (lazy build)
lv_obj_t* detailScr;
lv_obj_t* col;                     // card column (child of listScr)
lv_obj_t* wifiLabel;
lv_obj_t* totalVal;
lv_obj_t* totalSol;
lv_obj_t* card[kDcaMaxPlans];
lv_obj_t* cardLogo[kDcaMaxPlans];    // lv_image (logo) — hidden for monograms
lv_obj_t* cardChip[kDcaMaxPlans];    // monogram fallback circle label
lv_obj_t* cardTicker[kDcaMaxPlans];
lv_obj_t* cardValue[kDcaMaxPlans];
lv_obj_t* cardCountdown[kDcaMaxPlans];
lv_obj_t* cardAmount[kDcaMaxPlans];
lv_obj_t* emptyLabel;

lv_obj_t* dLogo;
lv_obj_t* dChip;
lv_obj_t* dTitle;
lv_obj_t* dStatVal[4];               // each buy / buys / held / worth
lv_obj_t* dCountdown;
lv_obj_t* pauseBtn;
lv_obj_t* pauseLabel;

lv_obj_t* newCard;                   // trailing "New plan" card
lv_obj_t* newLabel;

constexpr int32_t CARD_W = 192;
constexpr int32_t CARD_H = 58;
constexpr int32_t CARD_GAP = 4;
constexpr int32_t NEW_CARD = -1;     // newCard's user data

int8_t detailSlot = -1;
bool wifiOnline = false;   // remembered for the next lazy build

lv_obj_t* monogram(lv_obj_t* parent, int32_t size) {
  lv_obj_t* l = uiLabel(parent, &dm_sans_16, UI_COL_TEXT);
  lv_obj_set_size(l, size, size);
  lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(l, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_pad_top(l, (size - lv_font_get_line_height(&dm_sans_16)) / 2, 0);
  return l;
}

void openDetail(uint8_t slot);   // defined below
lv_obj_t* buildDetailScreen();
lv_obj_t* buildListScreen();

// Group membership must track visibility exactly: hidden cards in the
// focus group swallow LV_KEY_NEXT presses (focus moves to an invisible
// card and the buttons look dead). Rebuilds the group with the visible
// cards only — the plan slots plus the always-visible "+ New plan" card.
void groupSetCards(bool keepFocus) {
  if (!listScr) return;
  lv_obj_t* visible[kDcaMaxPlans + 1];
  uint8_t n = 0;
  for (size_t i = 0; i < g_ui.planCount; i++) visible[n++] = card[i];
  visible[n++] = newCard;
  uiGroupSet(visible, n, keepFocus);
}

// Monogram-chip fallback: white initials on the token color.
void fillChip(lv_obj_t* chip, const char* ticker) {
  size_t tl = strlen(ticker);
  char init[4] = { 0, 0, 0, 0 };
  if (tl <= 3) strlcpy(init, ticker, sizeof(init));
  else { init[0] = ticker[0]; init[1] = ticker[1]; }
  lv_label_set_text(chip, init);
  lv_obj_set_style_bg_color(chip, tokenColor(ticker), 0);
}

// Position value text, honoring the SOL/USD unit toggle ("--" unknown).
void fmtValue(const DcaPlan& p, char* buf, size_t n) {
  double usd = uiPlanValueUsd(p);
  if (usd <= 0.0) { strlcpy(buf, "--", n); return; }
  if (g_ui.amountInSol && g_ui.solUsd > 0.0f) {
    char q[12];
    uiFmtQty(usd / static_cast<double>(g_ui.solUsd), q, sizeof(q));
    snprintf(buf, n, "%s SOL", q);
  } else {
    uiFmtUsd(usd, buf, n);
  }
}

// --- header: total portfolio value + SOL equivalent ----------------------------

void headerFill() {
  if (!listScr) return;
  double total = 0.0;
  bool anyPrice = false;
  for (size_t i = 0; i < g_ui.planCount; i++) {
    double v = uiPlanValueUsd(g_ui.plans[i]);
    if (v > 0.0) { total += v; anyPrice = true; }
  }
  char buf[28];
  if (anyPrice) {
    uiFmtUsd(total, buf, sizeof(buf));
  } else {
    strlcpy(buf, g_ui.planCount > 0 ? "$--" : "$0.00", sizeof(buf));
  }
  lv_label_set_text(totalVal, buf);

  if (anyPrice && g_ui.solUsd > 0.0f) {
    snprintf(buf, sizeof(buf), "about %.2f SOL", total / static_cast<double>(g_ui.solUsd));
    lv_label_set_text(totalSol, buf);
    lv_obj_set_hidden(totalSol, false);
  } else {
    lv_obj_set_hidden(totalSol, true);
  }
}

// Fill one card from its plan slot.
void cardFill(uint8_t slot) {
  const DcaPlan& p = g_ui.plans[slot];
  bool paused = uiPlanPaused(p);
  bool od = !paused && uiPlanOverdue(slot);

  const lv_image_dsc_t* logo = logoFor(p.ticker);
  if (logo) {
    lv_image_set_src(cardLogo[slot], logo);
    lv_obj_set_hidden(cardLogo[slot], false);
    lv_obj_set_hidden(cardChip[slot], true);
  } else {
    fillChip(cardChip[slot], p.ticker);
    lv_obj_set_hidden(cardChip[slot], false);
    lv_obj_set_hidden(cardLogo[slot], true);
  }

  bool focused = lv_obj_has_state(card[slot], LV_STATE_FOCUSED);
  lv_color_t strong = focused ? UI_COL_INK : UI_COL_TEXT;
  lv_color_t quiet = focused ? UI_COL_INK_MUTED : UI_COL_MUTED;

  lv_label_set_text(cardTicker[slot], p.ticker);
  lv_obj_set_style_text_color(cardTicker[slot], strong, 0);

  char buf[24];
  fmtValue(p, buf, sizeof(buf));
  lv_label_set_text(cardValue[slot], buf);
  lv_obj_set_style_text_color(cardValue[slot], strong, 0);

  if (paused) strlcpy(buf, "paused", sizeof(buf));
  else uiFmtCountdown(p.nextBuyEpoch, g_ui.epoch, buf, sizeof(buf));
  lv_label_set_text(cardCountdown[slot], buf);
  lv_obj_set_style_text_color(cardCountdown[slot], od ? UI_COL_ON_REWARD : quiet, 0);
  lv_obj_set_style_bg_opa(cardCountdown[slot], od ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
  lv_obj_set_style_translate_x(cardCountdown[slot], od ? 0 : -6, 0);

  uiFmtAmount(p, buf, sizeof(buf));
  lv_label_set_text(cardAmount[slot], buf);
  lv_obj_set_style_text_color(cardAmount[slot], quiet, 0);
}

void cardPaint(lv_obj_t* obj) {
  int32_t slot = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(obj)));
  if (slot != NEW_CARD) { if (slot < g_ui.planCount) cardFill(static_cast<uint8_t>(slot)); }
  else lv_obj_set_style_text_color(newLabel,
      lv_obj_has_state(obj, LV_STATE_FOCUSED) ? UI_COL_INK : UI_COL_TEXT, 0);
}

void cardFocused(lv_event_t* e) {
  lv_obj_t* target = lv_event_get_target_obj(e);
  int32_t slot = static_cast<int32_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(target)));
  int32_t at = slot == NEW_CARD ? g_ui.planCount : slot;
  // Two cards fit. The focused one is on top, except the last of the list.
  int32_t top = at > 0 && at == g_ui.planCount ? at - 1 : at;
  lv_obj_scroll_to_y(col, top * (CARD_H + CARD_GAP), LV_ANIM_ON);
  cardPaint(target);
  uiBubbleFocus(target, true);
  uiSceneDots(listScr, UiDots::Right, g_ui.planCount + 1, static_cast<uint8_t>(at));
  uiSceneHintAction(listScr, slot == NEW_CARD ? "start" : "open");
}

void cardDefocused(lv_event_t* e) {
  lv_obj_t* target = lv_event_get_target_obj(e);
  cardPaint(target);
  uiBubbleFocus(target, false);
}

void cardClicked(lv_event_t* e) {
  lv_obj_t* target = lv_event_get_target_obj(e);
  uiPress(target);
  uint8_t slot = static_cast<uint8_t>(
      reinterpret_cast<intptr_t>(lv_obj_get_user_data(target)));
  openDetail(slot);
}

void newCardClicked(lv_event_t* e) {
  uiPress(lv_event_get_target_obj(e));
  uiScreenCreateShow();
}

// --- detail view ---------------------------------------------------------------

void detailFill() {
  if (detailSlot < 0 || detailSlot >= static_cast<int8_t>(g_ui.planCount)) return;
  const DcaPlan& p = g_ui.plans[detailSlot];
  bool paused = uiPlanPaused(p);
  bool od = !paused && uiPlanOverdue(static_cast<uint8_t>(detailSlot));

  const lv_image_dsc_t* logo = logoFor(p.ticker);
  if (logo) {
    lv_image_set_src(dLogo, logo);
    lv_obj_set_hidden(dLogo, false);
    lv_obj_set_hidden(dChip, true);
  } else {
    fillChip(dChip, p.ticker);
    lv_obj_set_hidden(dChip, false);
    lv_obj_set_hidden(dLogo, true);
  }

  char buf[48];
  if (p.priceUsd > 0.0f)
    snprintf(buf, sizeof(buf), "%s  $%.2f", p.ticker, static_cast<double>(p.priceUsd));
  else strlcpy(buf, p.ticker, sizeof(buf));
  lv_label_set_text(dTitle, buf);

  uiFmtAmount(p, buf, sizeof(buf));
  lv_label_set_text(dStatVal[0], buf);
  snprintf(buf, sizeof(buf), "%lu", static_cast<unsigned long>(p.buys));
  lv_label_set_text(dStatVal[1], buf);
  uiFmtQty(static_cast<double>(p.holdingsHeld), buf, sizeof(buf));
  lv_label_set_text(dStatVal[2], buf);
  fmtValue(p, buf, sizeof(buf));
  lv_label_set_text(dStatVal[3], buf);

  lv_label_set_text(pauseLabel, paused ? LV_SYMBOL_PLAY "  Resume" : LV_SYMBOL_PAUSE "  Pause");
  if (paused) {
    strlcpy(buf, "No buys while paused", sizeof(buf));
  } else {
    char cd[12];
    uiFmtCountdown(p.nextBuyEpoch, g_ui.epoch, cd, sizeof(cd));
    snprintf(buf, sizeof(buf), "Next buy %s", cd);
  }
  lv_label_set_text(dCountdown, buf);
  lv_obj_set_style_text_color(dCountdown, od ? UI_COL_REWARD : UI_COL_TEXT, 0);
}

void openDetail(uint8_t slot) {
  if (!detailScr) buildDetailScreen();
  detailSlot = static_cast<int8_t>(slot);
  detailFill();
  uiSceneHintAction(detailScr, uiPlanPaused(g_ui.plans[slot]) ? "resume" : "pause");
  lv_obj_t* one[1] = { pauseBtn };
  uiGroupSet(one, 1, false);
  lv_screen_load_anim(detailScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, false);
}

lv_obj_t* buildDetailScreen() {
  detailScr = lv_obj_create(nullptr);
  uiScene(detailScr, sky::Scene::LIST);

  dLogo = uiTokenLogo(detailScr);
  lv_obj_align(dLogo, LV_ALIGN_TOP_MID, 0, 14);
  dChip = monogram(detailScr, UI_TOKEN_LOGO);
  lv_obj_align(dChip, LV_ALIGN_TOP_MID, 0, 14);

  dTitle = uiLabelBox(detailScr, &dm_sans_16, UI_COL_TEXT, 190);
  lv_obj_align(dTitle, LV_ALIGN_TOP_MID, 0, 55);

  lv_obj_t* stats = uiBox(detailScr, 204, 72);
  lv_obj_set_style_bg_color(stats, UI_COL_CLOUD, 0);
  lv_obj_set_style_bg_opa(stats, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(stats, UI_RADIUS_CARD, 0);
  lv_obj_align(stats, LV_ALIGN_TOP_MID, 0, 79);
  static const char* const CAPTIONS[4] = { "each buy", "buys so far", "held", "worth" };
  for (int i = 0; i < 4; i++) {
    int32_t x = i % 2 ? 46 : -46, y = i / 2 ? 37 : 5;
    dStatVal[i] = uiLabelBox(stats, &dm_sans_14, UI_COL_INK, 88);
    lv_obj_align(dStatVal[i], LV_ALIGN_TOP_MID, x, y);
    lv_obj_t* cap = uiLabel(stats, &dm_sans_12, UI_COL_INK_MUTED);
    lv_label_set_text(cap, CAPTIONS[i]);
    lv_obj_align(cap, LV_ALIGN_TOP_MID, x, y + 15);
  }

  dCountdown = uiLabelBox(detailScr, &dm_sans_12, UI_COL_TEXT, 180);
  lv_obj_align(dCountdown, LV_ALIGN_TOP_MID, 0, 154);

  pauseBtn = uiButton(detailScr, "", 124);
  lv_obj_set_height(pauseBtn, 26);
  lv_obj_align(pauseBtn, LV_ALIGN_TOP_MID, 0, 171);
  pauseLabel = lv_obj_get_child(pauseBtn, 0);
  lv_obj_set_style_text_font(pauseLabel, &dm_sans_14, 0);

  uiSceneHint(detailScr, "pause");
  return detailScr;
}

// --- list screen builder (lazy — see the heap note at the top) -------------------

lv_obj_t* buildListScreen() {
  listScr = lv_obj_create(nullptr);
  uiScene(listScr, sky::Scene::LIST);

  lv_obj_t* title = uiLabel(listScr, &dm_sans_12, UI_COL_MUTED);
  lv_label_set_text(title, "Portfolio");
  lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 10);

  totalVal = uiLabel(listScr, &dm_sans_28, UI_COL_TEXT);
  lv_label_set_text(totalVal, "$0.00");
  lv_obj_align(totalVal, LV_ALIGN_TOP_MID, 0, 22);

  totalSol = uiLabel(listScr, &dm_sans_12, UI_COL_MUTED);
  lv_obj_align(totalSol, LV_ALIGN_TOP_MID, 0, 56);
  lv_obj_set_hidden(totalSol, true);

  wifiLabel = uiLabel(listScr, &dm_sans_12, UI_COL_PRIMARY);
  lv_label_set_text(wifiLabel, LV_SYMBOL_WIFI);
  lv_obj_align(wifiLabel, LV_ALIGN_TOP_LEFT, 40, 46);
  uiScreenDcaSetWifiOnline(wifiOnline);

  col = uiBubbleList(listScr, CARD_W + 8, 2 * CARD_H + CARD_GAP, CARD_GAP);
  lv_obj_align(col, LV_ALIGN_TOP_MID, 0, 76);

  for (size_t i = 0; i < kDcaMaxPlans; i++) {
    card[i] = uiBubble(col, CARD_W, CARD_H);
    lv_obj_set_clickable(card[i], true);
    lv_obj_set_user_data(card[i], reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    lv_obj_add_event_cb(card[i], cardClicked, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(card[i], cardFocused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(card[i], cardDefocused, LV_EVENT_DEFOCUSED, nullptr);
    // NOT added to the focus group here — groupSetCards() tracks visibility.

    cardLogo[i] = uiTokenLogo(card[i]);
    lv_obj_align(cardLogo[i], LV_ALIGN_LEFT_MID, 17, 0);
    cardChip[i] = monogram(card[i], UI_TOKEN_LOGO);
    lv_obj_align(cardChip[i], LV_ALIGN_LEFT_MID, 17, 0);

    cardTicker[i] = uiLabelBox(card[i], &dm_sans_14, UI_COL_TEXT, 62, LV_TEXT_ALIGN_LEFT);
    lv_obj_align(cardTicker[i], LV_ALIGN_TOP_LEFT, 59, 11);
    cardValue[i] = uiLabelBox(card[i], &dm_sans_14, UI_COL_TEXT, 70, LV_TEXT_ALIGN_RIGHT);
    lv_obj_align(cardValue[i], LV_ALIGN_TOP_RIGHT, -18, 11);

    cardCountdown[i] = uiLabel(card[i], &dm_sans_12, UI_COL_MUTED);
    lv_obj_set_style_bg_color(cardCountdown[i], UI_COL_REWARD, 0);
    lv_obj_set_style_radius(cardCountdown[i], UI_RADIUS_PILL, 0);
    lv_obj_set_style_pad_hor(cardCountdown[i], 6, 0);
    lv_obj_align(cardCountdown[i], LV_ALIGN_TOP_LEFT, 59, 31);
    cardAmount[i] = uiLabelBox(card[i], &dm_sans_12, UI_COL_MUTED, 58, LV_TEXT_ALIGN_RIGHT);
    lv_obj_align(cardAmount[i], LV_ALIGN_TOP_RIGHT, -18, 31);

    lv_obj_set_hidden(card[i], true);
  }

  // Trailing "New plan" card: always visible, sits after the last plan.
  newCard = uiBubble(col, CARD_W, CARD_H);
  lv_obj_set_clickable(newCard, true);
  lv_obj_set_user_data(newCard, reinterpret_cast<void*>(static_cast<intptr_t>(NEW_CARD)));
  lv_obj_add_event_cb(newCard, newCardClicked, LV_EVENT_CLICKED, nullptr);
  lv_obj_add_event_cb(newCard, cardFocused, LV_EVENT_FOCUSED, nullptr);
  lv_obj_add_event_cb(newCard, cardDefocused, LV_EVENT_DEFOCUSED, nullptr);
  lv_obj_align(uiIcon(newCard, &icon_plus), LV_ALIGN_LEFT_MID, 23, 0);
  newLabel = uiLabel(newCard, &dm_sans_16, UI_COL_TEXT);
  lv_label_set_text(newLabel, "New plan");
  lv_obj_align(newLabel, LV_ALIGN_LEFT_MID, 59, 0);

  emptyLabel = uiLabel(listScr, &dm_sans_14, UI_COL_TEXT);
  lv_obj_set_width(emptyLabel, 180);
  lv_obj_set_style_text_align(emptyLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_text(emptyLabel, "Pick a token, an amount and how often to buy");
  lv_obj_align(emptyLabel, LV_ALIGN_TOP_MID, 0, 146);

  uiSceneHint(listScr, "open");

  // Cards/empty state reflect the plan mirror immediately on build.
  for (size_t i = 0; i < kDcaMaxPlans; i++) {
    if (i < g_ui.planCount) {
      cardFill(static_cast<uint8_t>(i));
      lv_obj_set_hidden(card[i], false);
    } else {
      lv_obj_set_hidden(card[i], true);
    }
  }
  bool empty = g_ui.planCount == 0;
  lv_obj_set_hidden(emptyLabel, !empty);

  return listScr;
}

} // namespace

// Eager half of the bring-up (ui::begin): the logo descriptors are static
// and cheap; the list screen itself builds lazily on first show.
lv_obj_t* uiScreenDcaCreate() {
  buildLogos();
  return nullptr;
}

bool uiScreenDcaOnList() {
  return listScr && lv_screen_active() == listScr;
}

// Free the card column but keep the screen shell (header stays up during
// the 160 ms exit animation): lets the create wheel build its drum before
// the shell is auto-deleted — the two full screens never coexist.
void uiScreenDcaShrinkList() {
  if (!listScr || !col) return;
  uiGroupSet(nullptr, 0, false);   // no dangling focused objects
  lv_obj_delete(col);   // the cards go with it, and their animations
  col = nullptr;
}

void uiScreenDcaListFreed() {
  // The screen object was deleted via an exit transition's auto_del; only
  // the pointers need clearing (card/* pointers dangle with it — every
  // entry point guards on listScr).
  listScr = nullptr;
  g_ui.dcaScreen = nullptr;
}

void uiScreenDcaReleaseDetail() {
  if (!detailScr || lv_screen_active() == detailScr) return;
  lv_obj_delete(detailScr);
  detailScr = nullptr;
}

void uiScreenDcaShow() {
  // Returning from the create wheel? Free its drum FIRST so this list can
  // rebuild underneath (return-trip heap peak — see uiScreenCreateShrink).
  bool fromCreate = g_ui.createScreen && lv_screen_active() == g_ui.createScreen;
  if (fromCreate) uiScreenCreateShrink();
  // Same for the menu's rows: the two lists never coexist.
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (freeMenu) {
    uiScreenMenuShrink();
  } else if (g_ui.menuScreen && lv_display_get_screen_prev(nullptr) != g_ui.menuScreen) {
    lv_obj_delete(g_ui.menuScreen);   // left behind by the code lock screen
    uiScreenMenuFreed();
  }
  if (!listScr) { buildListScreen(); g_ui.dcaScreen = listScr; }
  detailSlot = -1;
  headerFill();
  groupSetCards(false);
  // Lazy screens (menu / create) free their shells on exit via auto_del.
  lv_screen_load_anim(listScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0,
                      fromCreate || freeMenu);
  if (fromCreate) uiScreenCreateFreed();
  if (freeMenu) uiScreenMenuFreed();
}

void uiScreenPetShow() {
  if (detailSlot >= 0) detailSlot = -1;
  uiGroupSet(nullptr, 0, false);   // the pet screen has no focusables
  // Lazy screens (menu / create / portfolio / lock / ota / connect / nearby /
  // style picker / games / wallet) free on exit.
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  bool freeCreate = g_ui.createScreen && lv_screen_active() == g_ui.createScreen;
  bool freeDca = listScr && lv_screen_active() == listScr;
  bool freeLock = g_ui.lockScreen && lv_screen_active() == g_ui.lockScreen;
  bool freeOta = g_ui.otaScreen && lv_screen_active() == g_ui.otaScreen;
  bool freeConnect = g_ui.connectScreen && lv_screen_active() == g_ui.connectScreen;
  bool freeNearby = g_ui.nearbyScreen && lv_screen_active() == g_ui.nearbyScreen;
  bool freeStyle = g_ui.styleScreen && lv_screen_active() == g_ui.styleScreen;
  bool freeGames = g_ui.gamesScreen && lv_screen_active() == g_ui.gamesScreen;
  bool freeWallet = g_ui.walletScreen && lv_screen_active() == g_ui.walletScreen;
  lv_screen_load_anim(g_ui.petScreen, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 160, 0,
                      freeMenu || freeCreate || freeDca || freeLock ||
                      freeOta || freeConnect || freeNearby || freeStyle || freeGames ||
                      freeWallet);
  if (freeMenu) uiScreenMenuFreed();
  if (freeCreate) uiScreenCreateFreed();
  if (freeDca) uiScreenDcaListFreed();
  if (freeLock) uiScreenLockFreed();
  if (freeOta) uiScreenOtaFreed();
  if (freeConnect) uiScreenConnectFreed();
  if (freeNearby) uiScreenNearbyFreed();
  if (freeStyle) uiScreenStyleFreed();
  if (freeGames) uiScreenGamesFreed();
  if (freeWallet) uiScreenWalletFreed();
}

void uiScreenDcaPlansChanged() {
  if (listScr) {
    for (size_t i = 0; i < kDcaMaxPlans; i++) {
      if (i < g_ui.planCount) {
        cardFill(static_cast<uint8_t>(i));
        lv_obj_set_hidden(card[i], false);
      } else {
        lv_obj_set_hidden(card[i], true);
      }
    }
    bool empty = g_ui.planCount == 0;
    lv_obj_set_hidden(emptyLabel, !empty);
    // Keep group membership in sync with visibility, but only while a
    // portfolio screen is up — the menu screen owns the group when active.
    lv_obj_t* act = lv_screen_active();
    if (act == listScr || act == detailScr) groupSetCards(true);
    headerFill();
  }
  if (detailSlot >= 0) {
    if (detailSlot < static_cast<int8_t>(g_ui.planCount)) detailFill();
    else uiScreenDcaCloseDetail();
  }
  uiScreenPetPlansChanged();
}

void uiScreenDcaHeaderChanged() {
  headerFill();   // guards on listScr itself
  if (g_ui.amountInSol) uiScreenDcaTick();   // SOL-denominated labels moved
}

void uiScreenDcaTick() {
  if (!listScr) return;
  for (size_t i = 0; i < g_ui.planCount; i++) cardFill(static_cast<uint8_t>(i));
  if (detailSlot >= 0) detailFill();
}

bool uiScreenDcaDetailOpen() {
  return detailSlot >= 0 && lv_screen_active() == detailScr;
}

void uiScreenDcaCloseDetail() {
  int8_t from = detailSlot;
  detailSlot = -1;
  groupSetCards(true);
  if (from >= 0 && from < static_cast<int8_t>(g_ui.planCount)) lv_group_focus_obj(card[from]);
  lv_screen_load_anim(listScr, LV_SCR_LOAD_ANIM_MOVE_RIGHT, 160, 0, false);
}

void uiScreenDcaToggleAmountUnit() {
  if (g_ui.solUsd <= 0.0f) return;   // SOL mode needs the rate
  g_ui.amountInSol = !g_ui.amountInSol;
  uiScreenDcaTick();
  uiScreenPetPlansChanged();   // the chip honors the unit too
}

bool uiScreenDcaFocusAdvance() {
  if (!listScr) return false;
  lv_obj_t* f = lv_group_get_focused(g_ui.group);
  lv_obj_t* first = g_ui.planCount > 0 ? card[0] : newCard;
  if (!f || f == newCard) lv_group_focus_obj(first);
  else lv_group_focus_next(g_ui.group);
  return true;
}

bool uiScreenDcaFocusPrev() {
  if (!listScr) return false;
  lv_obj_t* f = lv_group_get_focused(g_ui.group);
  lv_obj_t* first = g_ui.planCount > 0 ? card[0] : newCard;
  if (!f || f == first) lv_group_focus_obj(newCard);
  else lv_group_focus_prev(g_ui.group);
  return true;
}

void uiScreenDcaTogglePause() {
  if (detailSlot < 0 || detailSlot >= static_cast<int8_t>(g_ui.planCount)) return;
  if (g_ui.actions.togglePause)
    g_ui.actions.togglePause(static_cast<uint8_t>(detailSlot));
  if (detailSlot >= 0 && detailSlot < static_cast<int8_t>(g_ui.planCount))
    uiSceneHintAction(detailScr, uiPlanPaused(g_ui.plans[detailSlot]) ? "resume" : "pause");
  uiPress(pauseBtn);
}

void uiScreenDcaSetWifiOnline(bool online) {
  wifiOnline = online;
  if (listScr) lv_obj_set_style_text_opa(wifiLabel, online ? LV_OPA_COVER : LV_OPA_40, 0);
}
