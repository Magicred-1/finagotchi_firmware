/*
  ui_internal.h — shared state + cross-module hooks for the src/ui/ layer.
  Not part of the public bridge (that is ui.h); only the ui/*.cpp modules
  include this. The look (colors, bubbles, scenes) comes from theme.h.
*/

#pragma once

#include <lvgl.h>
#include "ui.h"
#include "theme.h"

// Shared UI state, owned by ui.cpp.
struct UiState {
  TFT_eSPI*      tft = nullptr;
  FinagotchiPet* pet = nullptr;
  ui::Actions    actions = {};
  bool           ready = false;   // ui::begin finished; setters are safe

  lv_obj_t*   petScreen = nullptr;
  lv_obj_t*   dcaScreen = nullptr;
  lv_obj_t*   menuScreen = nullptr;
  lv_obj_t*   createScreen = nullptr;
  lv_obj_t*   lockScreen = nullptr;
  lv_obj_t*   otaScreen = nullptr;
  lv_obj_t*   connectScreen = nullptr;
  lv_obj_t*   nearbyScreen = nullptr;
  lv_obj_t*   styleScreen = nullptr;
  lv_obj_t*   gamesScreen = nullptr;
  lv_obj_t*   walletScreen = nullptr;
  lv_group_t* group = nullptr;
  bool        locked = false;      // parental gate: pet screen only until unlocked

  // DCA plan mirror (ui::setDcaPlan/clearDcaPlans)
  DcaPlan  plans[kDcaMaxPlans] = {};
  bool     overdue[kDcaMaxPlans] = {};
  uint8_t  planCount = 0;

  uint32_t epoch = 0;          // wall clock; 0 = never synced
  float    solUsd = 0.0f;      // SOL/USD; <= 0 = unknown
  char     wallet[45] = "";     // owner's Solana address; "" = not linked
  bool     muted = false;       // buzzer + motor off (menu "Sound")
};
extern UiState g_ui;

// ui_util.cpp — formatting helpers ported from the old pet.cpp chrome.
void uiFmtVal(uint32_t v, char* buf, size_t n);
void uiFmtCountdown(uint32_t nextBuyEpoch, uint32_t nowEpoch, char* buf, size_t n);
void uiFmtAmount(const DcaPlan& p, char* buf, size_t n);   // dollars
void uiFmtUsd(double usd, char* buf, size_t n);            // "$1,234.56" / "$12.3k"
void uiFmtQty(double q, char* buf, size_t n);             // "0.0045" / "12.5" / "12.3k"
const char* uiStageName(uint8_t subStage);
bool uiPlanOverdue(uint8_t slot);   // flagged, or epoch simply passed
bool uiPlanPaused(const DcaPlan& p);  // disabled or epoch 0 -> PAUSED state
double uiPlanValueUsd(const DcaPlan& p);   // holdings x price; <=0 = unknown

// ui.cpp
// Rebuild the focus group to hold exactly the given objects (hidden cards
// must NEVER stay in the group — LV_KEY_NEXT would focus invisible cards).
// keepFocus preserves the focused object when it is still a member.
void uiGroupSet(lv_obj_t* const* objs, uint8_t n, bool keepFocus);

// display.cpp
void uiDisplayInit(TFT_eSPI* tft);

// celebrate.cpp — the full-screen level-up / streak moment on lv_layer_top.
enum class Celebration : uint8_t { None, Stage, Streak };
void uiCelebrateShow(Celebration kind, uint32_t value);
bool uiCelebrateActive();
bool uiCelebrateDismiss();   // false in its first moment, when it can't be closed

// input.cpp
void uiInputInit();
void uiInputUpdate();   // poll buttons; called from ui::update()

// screen_pet.cpp
lv_obj_t* uiScreenPetCreate();
void uiScreenPetSyncWait(bool on);
void uiScreenPetSetStats(uint32_t streakDays, uint32_t points, uint8_t happiness);
void uiScreenPetSetSubStage(uint8_t subStage);
void uiScreenPetSetCare(int32_t secondsLeft);   // <0 hides the care clock
void uiScreenPetSetName(const char* name);
void uiScreenPetSetConnected(bool connected);
void uiScreenPetSetBattery(int pct);     // <0 hides (USB power)
void uiScreenPetSetWifiOnline(bool online);  // Wi-Fi glyph, top-right
void uiScreenPetToast(const char* text, bool reward); // toasts ride lv_layer_top()
void uiScreenPetSay(const char* text, bool party);  // speech bubble, ~2 s
void uiScreenPetEats(const char* ticker, const char* after);
const char* uiScreenPetName();           // the app's pet name, or "Finagotchi"
void uiScreenPetPlansChanged();          // next-buy chip refresh
void uiScreenPetTick();                  // 1 s countdown refresh

// screen_dca.cpp (portfolio / positions)
lv_obj_t* uiScreenDcaCreate();
void uiScreenDcaReleaseDetail();         // free the inactive detail before lazy screens
bool uiScreenDcaOnList();                // list screen exists and is active
void uiScreenDcaShrinkList();            // free the card column (heap peak)
void uiScreenDcaListFreed();             // screen object deleted (auto_del)
void uiScreenDcaShow();                  // BTN2 short on the pet screen
void uiScreenPetShow();                  // escape: back to the pet screen
void uiScreenDcaPlansChanged();
void uiScreenDcaTick();                  // 1 s countdown refresh
bool uiScreenDcaDetailOpen();
void uiScreenDcaCloseDetail();
bool uiScreenDcaFocusAdvance();          // false: no more cards -> next screen
bool uiScreenDcaFocusPrev();             // crown CCW; false: first card -> back out
void uiScreenDcaTogglePause();           // detail confirm: pause/resume
void uiScreenDcaSetWifiOnline(bool online);  // Wi-Fi glyph, portfolio header

// screen_create.cpp ("+ New plan" wheel: token -> amount -> frequency drums)
// Widgets are built lazily on first show and freed on exit (boot-heap
// discipline; see ui.cpp).
void uiScreenCreateShow();               // from the "+ New plan" card
void uiScreenCreateFreed();              // screen object deleted (auto_del)
void uiScreenCreateShrink();             // free drum/summary widgets pre-return
void uiScreenCreateBack();               // back input: previous drum / exit
void uiScreenCreateFocusAdvance();       // short: next option (wraps) / edit
void uiScreenCreateFocusPrev();          // crown CCW: previous option (wraps)
void uiScreenCreateActivate(float nowSec); // long: confirm drum / CREATE
void uiScreenCreateSetTickers(const char* const* tickers, uint8_t n);

// screen_dca.cpp shared helper: token logo descriptor (nullptr = unknown).
constexpr int32_t UI_TOKEN_LOGO = 36;
const lv_image_dsc_t* uiTokenLogoDsc(const char* ticker);
lv_obj_t* uiTokenLogo(lv_obj_t* parent);   // round image for those

// screen_menu.cpp (launcher app list) — lazy build + free, same pattern
void uiScreenMenuShow();                 // restores the previous row
void uiScreenMenuShrink();               // free rows before building a child screen
void uiScreenMenuFreed();                // screen object deleted (auto_del)
void uiScreenMenuActivate(float nowSec); // crown push: run the focused row
bool uiScreenMenuFocusAdvance();         // wraps last -> first
bool uiScreenMenuFocusPrev();            // wraps first -> last
void uiScreenMenuSetAccessory(const char* name);
void uiScreenMenuSetMood(const char* name);
void uiScreenMenuSetBackdrop(const char* name);
void uiScreenMenuSetLock(const char* name);
void uiScreenMenuSetWifi(const char* name);
void uiScreenMenuRefresh();              // wallet / sound state changed

// Back/cancel from the menu: the list is flat (no pages), so it always
// exits to the pet screen.
void uiScreenMenuBack();

// screen_lock.cpp (parental code pad) — lazy build + free, same pattern.
// Modes: 0 unlock, 1 set new, 2 set confirm (internal), 3 remove.
void uiScreenLockShow(int mode);
void uiScreenLockFreed();                // screen object deleted (auto_del)
bool uiScreenLockActive();               // lock screen is the active screen
void uiScreenLockNext();                 // short press: next digit (0-9 wrap)
void uiScreenLockPrev();                 // crown CCW: previous digit (9-0 wrap)
void uiScreenLockConfirm();              // long press: confirm digit / finish

// screen_ota.cpp (firmware update confirm) — lazy build + free, same pattern.
// Nothing to navigate: push/long = confirm (actions.otaConfirm -> schedule +
// reboot into OTA mode), back/cancel = abort (actions.otaCancel + menu).
void uiScreenOtaShow(const char* newVersion, uint32_t size);
void uiScreenOtaFreed();                 // screen object deleted (auto_del)
bool uiScreenOtaActive();                // OTA screen is the active screen
void uiScreenOtaConfirm();               // push / long press
void uiScreenOtaCancel();                // back / cancel

// screen_connect.cpp ("get the app" QR prompt, menu "Wi-Fi" row) — lazy
// build + free, same pattern. Wi-Fi provisioning itself is app-only (BLE
// "ssid\npass[\ndeviceToken]" write, main.cpp processProvision): typing
// credentials on a two-button carousel was the worst UX on the device, so
// the row instead shows the per-platform app-download QR codes and the
// phone does the pairing.
void uiScreenConnectShow();              // menu "Wi-Fi" row
void uiScreenConnectFreed();             // screen object deleted (auto_del)
bool uiScreenConnectActive();            // connect screen is the active screen
void uiScreenConnectToggle();            // switch the iOS/Android tab
void uiScreenConnectSetStatus(const char* text);  // cached provisioning state

// screen_nearby.cpp — BLE proximity radar, lazy build + free.
// screen_wallet.cpp — the owner's address as a QR code and in full.
void uiScreenWalletShow();
void uiScreenWalletFreed();
bool uiScreenWalletActive();
void uiScreenWalletFlip();               // crown / push: QR <-> full address
void uiScreenWalletRefresh();            // the address changed

void uiScreenNearbyShow();
void uiScreenNearbyFreed();
bool uiScreenNearbyActive();
void uiScreenNearbyFocusAdvance();
void uiScreenNearbyFocusPrev();
void uiScreenNearbyActivate();
void uiScreenNearbyTick();

// screen_style.cpp — clothes and mood picker dialogs, lazy build + free.
enum class StylePicker : uint8_t { Clothes, Mood };
void uiScreenStyleShow(StylePicker picker);
void uiScreenStyleFreed();
bool uiScreenStyleActive();
void uiScreenStyleNext();
void uiScreenStylePrev();
void uiScreenStyleActivate(float nowSec);
void uiScreenStyleBack();

// screen_games.cpp — crown-controlled mini-games, lazy build + free.
void uiScreenGamesShow();
void uiScreenGamesFreed();
bool uiScreenGamesActive();
void uiScreenGamesNext();
void uiScreenGamesPrev();
void uiScreenGamesActivate();
void uiScreenGamesBack();
void uiScreenGamesShowFriends(uint8_t focus);
bool uiGamesFineCrown();     // every crown detent counts
bool uiGamesQuietCrown();    // no click per detent

// screen_versus.cpp — two-player games over BLE, lazy build + free.
void uiScreenVersusShow(uint8_t game);
void uiScreenVersusFreed();
bool uiScreenVersusActive();
void uiScreenVersusTurn(int direction);
void uiScreenVersusActivate();
void uiScreenVersusBack();
bool uiVersusPlaying();
bool uiVersusQuiet();

// arena_draw.cpp — paddles, balls and rings drawn by hand, centred on the panel.
lv_obj_t* uiArena(lv_obj_t* parent, lv_event_cb_t draw);
lv_layer_t* uiArenaLayer(lv_event_t* e);                             // in the draw callback
void uiArenaArc(lv_layer_t* layer, float from, float to, int radius, int width,
                lv_color_t color, lv_opa_t opa);
void uiArenaBall(lv_layer_t* layer, float x, float y, int r);
void uiArenaTouchBall(lv_obj_t* arena, float x, float y, int r);      // redraw there
void uiArenaTouchArc(lv_obj_t* arena, float angle, float half, int radius, int width);
