/*
  screen_nearby.cpp — pets found over BLE, lazy build + free.

  Your pet sits in the middle with the others around it: the closer the
  signal, the closer the pet. A ring spreads out while the radio listens.
  Turning walks through the pets, then "wave at everyone".
*/

#include "ui_internal.h"
#include "../nearby.h"

namespace {

constexpr int CENTER_X = 120;
constexpr int CENTER_Y = 115;
constexpr int SELF_SIZE = 40;
constexpr int PEER_SIZE = 28;
constexpr int RING_MAX = 66;                  // the ring stops before the text
constexpr int ZONE_RADIUS[3] = { 37, 43, 49 };

lv_obj_t* nearbyScr;
lv_obj_t* titleLabel;
lv_obj_t* selectedLabel;
lv_obj_t* ring;
lv_obj_t* marker;                             // halo behind the selected pet
lv_obj_t* self;
lv_obj_t* buddies[kNearbyMaxPeers];
lv_obj_t* allBtn;
lv_timer_t* ringTimer;
NearbyPeer peers[kNearbyMaxPeers];
uint8_t peerCount = 0;
uint8_t selected = 0;                         // peerCount = everyone
uint8_t ringSize = 0;

const char* zoneName(int16_t rssi) {
  int zone = nearbyZone(rssi);
  return zone == 0 ? "right here" : (zone == 1 ? "close by" : "further away");
}

void refreshPeers() {
  if (!nearbyScr) return;
  peerCount = nearbyCopyPeers(peers, kNearbyMaxPeers);
  if (selected > peerCount) selected = peerCount;

  for (uint8_t i = 0; i < kNearbyMaxPeers; i++) {
    lv_obj_set_hidden(buddies[i], i >= peerCount);
    if (i >= peerCount) continue;
    // Past five pets the inner circle would overlap, so everyone moves out.
    int radius = peerCount > 5 ? ZONE_RADIUS[2] : ZONE_RADIUS[nearbyZone(peers[i].rssi)];
    float angle = (-90.0f + 360.0f * i / peerCount) * static_cast<float>(DEG_TO_RAD);
    int x = CENTER_X + static_cast<int>(lroundf(cosf(angle) * radius));
    int y = CENTER_Y + static_cast<int>(lroundf(sinf(angle) * radius));
    lv_obj_set_pos(buddies[i], x - PEER_SIZE / 2, y - PEER_SIZE / 2);
    uiBuddyStage(buddies[i], peers[i].stage);
    if (i == selected) lv_obj_set_pos(marker, x - PEER_SIZE / 2 - 4, y - PEER_SIZE / 2 - 4);
  }
  bool one = selected < peerCount;
  lv_obj_set_hidden(marker, !one);
  lv_obj_set_hidden(allBtn, peerCount == 0);
  lv_obj_set_style_bg_color(allBtn, one ? UI_COL_PRIMARY : UI_COL_REWARD, 0);

  char buf[48];
  bool off = !nearbyIsDemo() && !nearbyRadioEnabled();
  if (off || !peerCount) strlcpy(buf, "Nearby", sizeof(buf));
  else snprintf(buf, sizeof(buf), peerCount == 1 ? "%u pet%s" : "%u pets%s",
                static_cast<unsigned>(peerCount), nearbyIsDemo() ? " (demo)" : "");
  lv_label_set_text(titleLabel, buf);

  if (off) strlcpy(buf, "Radio is off", sizeof(buf));
  else if (peerCount == 0) strlcpy(buf, "Looking for pets", sizeof(buf));
  else if (!one) strlcpy(buf, "Everyone", sizeof(buf));
  else snprintf(buf, sizeof(buf), "Pet %03X, %s", static_cast<unsigned>(peers[selected].id & 0xFFF),
                zoneName(peers[selected].rssi));
  lv_label_set_text(selectedLabel, buf);
}

// One ring grows out of your pet and starts over. Its border thins as it goes.
void ringTick(lv_timer_t*) {
  if (!ring || lv_screen_active() != nearbyScr) return;
  ringSize = ringSize >= RING_MAX ? SELF_SIZE / 2 : ringSize + 1;
  lv_obj_set_size(ring, ringSize * 2, ringSize * 2);
  lv_obj_set_pos(ring, CENTER_X - ringSize, CENTER_Y - ringSize);
  int left = RING_MAX - ringSize;
  lv_obj_set_style_border_opa(ring, static_cast<lv_opa_t>(30 + left * 3), 0);
}

void buildNearbyScreen() {
  nearbyScr = lv_obj_create(nullptr);
  uiScene(nearbyScr, sky::Scene::LIST);

  titleLabel = uiLabel(nearbyScr, &dm_sans_16, UI_COL_TEXT);
  lv_obj_align(titleLabel, LV_ALIGN_TOP_MID, 0, 10);
  selectedLabel = uiLabelBox(nearbyScr, &dm_sans_12, UI_COL_MUTED, 164);
  lv_obj_align(selectedLabel, LV_ALIGN_TOP_MID, 0, 31);

  ring = uiBox(nearbyScr, SELF_SIZE, SELF_SIZE);
  lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(ring, 3, 0);
  lv_obj_set_style_border_color(ring, UI_COL_PRIMARY, 0);
  ringSize = SELF_SIZE / 2;

  marker = uiBox(nearbyScr, PEER_SIZE + 8, PEER_SIZE + 8);
  lv_obj_set_style_radius(marker, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(marker, UI_COL_REWARD, 0);
  lv_obj_set_style_bg_opa(marker, LV_OPA_COVER, 0);

  self = uiBuddy(nearbyScr, SELF_SIZE);
  uiBuddyStage(self, static_cast<uint8_t>(g_ui.pet->state()));
  lv_obj_set_pos(self, CENTER_X - SELF_SIZE / 2, CENTER_Y - SELF_SIZE / 2);

  for (uint8_t i = 0; i < kNearbyMaxPeers; i++) buddies[i] = uiBuddy(nearbyScr, PEER_SIZE);

  allBtn = uiButton(nearbyScr, "Wave at all", 94);
  lv_obj_set_height(allBtn, 20);
  lv_obj_set_style_text_font(lv_obj_get_child(allBtn, 0), &dm_sans_12, 0);
  lv_obj_align(allBtn, LV_ALIGN_TOP_MID, 0, 184);

  uiSceneHint(nearbyScr, "wave");
  ringTimer = lv_timer_create(ringTick, 50, nullptr);
}

void select(uint8_t next) {
  selected = next;
  refreshPeers();
  if (selected < peerCount) uiNudge(buddies[selected], -4);
  else if (peerCount) uiNudge(allBtn, -3);
}

} // namespace

void uiScreenNearbyShow() {
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (freeMenu) uiScreenMenuShrink();
  if (!nearbyScr) { buildNearbyScreen(); g_ui.nearbyScreen = nearbyScr; }
  selected = 0;
  uiGroupSet(nullptr, 0, false);
  refreshPeers();
  lv_screen_load_anim(nearbyScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeMenu);
  if (freeMenu) uiScreenMenuFreed();
}

void uiScreenNearbyFreed() {
  if (ringTimer) { lv_timer_delete(ringTimer); ringTimer = nullptr; }
  for (uint8_t i = 0; i < kNearbyMaxPeers; i++) buddies[i] = nullptr;
  nearbyScr = titleLabel = selectedLabel = ring = marker = self = allBtn = nullptr;
  g_ui.nearbyScreen = nullptr;
}

bool uiScreenNearbyActive() {
  return nearbyScr && lv_screen_active() == nearbyScr;
}

void uiScreenNearbyFocusAdvance() {
  select((selected + 1) % (peerCount + 1));
}

void uiScreenNearbyFocusPrev() {
  select((selected + peerCount) % (peerCount + 1));
}

// A wave is one broadcast either way: every pet in range sees it.
void uiScreenNearbyActivate() {
  if (!peerCount) { ui::enqueueToast("No pets nearby yet"); return; }
  if (!nearbySendWave()) { ui::enqueueToast("Radio is off"); return; }
  ui::enqueueToast("Wave sent");
  uiNudge(self, -8);
  g_ui.pet->react(PetReaction::REACT_DANCE, millis() / 1000.0f);
}

void uiScreenNearbyTick() {
  if (uiScreenNearbyActive()) refreshPeers();
}
