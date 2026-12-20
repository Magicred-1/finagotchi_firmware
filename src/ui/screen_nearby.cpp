/*
  screen_nearby.cpp — pets found over BLE, drawn as a sonar. Lazy build + free.

  Your pet sits in the middle of a radar disc with three range rings. A beam
  sweeps round and leaves a fading trail; every pet it passes pings. The
  closer the signal, the closer the pet. A new pet lands with a flash, the
  selected one is linked to yours by a beam, and a wave goes out as a gold
  shockwave that bumps each pet as it reaches them.

  Everything moving is drawn in one DRAW_MAIN callback on a single object
  (no per-effect widgets), and only the disc is redrawn between waves.
  Turning walks through the pets, then "wave at everyone".
*/

#include "ui_internal.h"
#include "../nearby.h"

#include <math.h>

namespace {

constexpr int CENTER_X = 120;
constexpr int CENTER_Y = 113;
constexpr int SELF_SIZE = 36;
constexpr int PEER_SIZE = 26;
constexpr int DISC_R = 64;                    // radar disc, inside the text
constexpr int ZONE_RADIUS[3] = { 35, 45, 55 };
constexpr uint32_t SWEEP_MS = 2600;           // one turn of the beam
constexpr uint32_t RIPPLE_MS = 2000;          // pulse from your pet to the rim
constexpr uint32_t ARRIVE_MS = 700;           // flash when a pet shows up
constexpr uint32_t WAVE_MS = 1300;            // shockwave to the screen edge
constexpr int WAVE_REACH = 150;
constexpr uint32_t FRAME_MS = 33;

const lv_color_t COL_DISC = lv_color_hex(0x05173A);
const lv_color_t COL_BEAM = lv_color_hex(0x8DC9F6);
const lv_color_t COL_BEAM_HOT = lv_color_hex(0xE6F4FF);
const lv_color_t COL_GOLD = lv_color_hex(0xFFD98A);

lv_obj_t* nearbyScr;
lv_obj_t* titleLabel;
lv_obj_t* selectedLabel;
lv_obj_t* radar;                              // draws disc, beam, pings, waves
lv_obj_t* self;
lv_obj_t* buddies[kNearbyMaxPeers];
lv_obj_t* allBtn;
lv_timer_t* frameTimer;
NearbyPeer peers[kNearbyMaxPeers];
uint8_t peerCount = 0;
uint8_t shownCount = 0;                       // pets already on the disc
uint8_t selected = 0;                         // peerCount = everyone

// Per pet slot: where it sits (relative to the center), its bearing for the
// beam, and when it landed.
int16_t peerX[kNearbyMaxPeers], peerY[kNearbyMaxPeers];
float peerAngle[kNearbyMaxPeers];
uint32_t peerArrived[kNearbyMaxPeers];

uint32_t openedAt = 0;
uint32_t waveAt = 0;                          // 0 = no shockwave running
uint8_t waveHit = 0;                          // pets the shockwave reached

float sweepAngle(uint32_t now) {               // LVGL angles: 0 = east, clockwise
  return fmodf(270.0f + 360.0f * static_cast<float>((now - openedAt) % SWEEP_MS) / SWEEP_MS, 360.0f);
}

void fillCircle(lv_layer_t* layer, int cx, int cy, int r, lv_color_t color, lv_opa_t opa) {
  lv_draw_fill_dsc_t d;
  lv_draw_fill_dsc_init(&d);
  d.radius = LV_RADIUS_CIRCLE;
  d.color = color;
  d.opa = opa;
  lv_area_t a = { cx - r, cy - r, cx + r - 1, cy + r - 1 };
  lv_draw_fill(layer, &d, &a);
}

void ring(lv_layer_t* layer, int cx, int cy, int r, int width, lv_color_t color, lv_opa_t opa) {
  if (r <= 0 || opa < 4) return;
  lv_draw_arc_dsc_t d;
  lv_draw_arc_dsc_init(&d);
  d.center = { cx, cy };
  d.radius = static_cast<uint16_t>(r);
  d.width = width;
  d.start_angle = 0;
  d.end_angle = 360;
  d.color = color;
  d.opa = opa;
  lv_draw_arc(layer, &d);
}

void line(lv_layer_t* layer, int x1, int y1, int x2, int y2, int width, lv_color_t color, lv_opa_t opa) {
  lv_draw_line_dsc_t d;
  lv_draw_line_dsc_init(&d);
  d.p1 = { static_cast<lv_value_precise_t>(x1), static_cast<lv_value_precise_t>(y1) };
  d.p2 = { static_cast<lv_value_precise_t>(x2), static_cast<lv_value_precise_t>(y2) };
  d.width = width;
  d.color = color;
  d.opa = opa;
  d.round_start = d.round_end = 1;
  lv_draw_line(layer, &d);
}

void radarDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  lv_area_t c;
  lv_obj_get_coords(radar, &c);
  const int cx = c.x1 + CENTER_X, cy = c.y1 + CENTER_Y;
  const uint32_t now = millis();

  // Disc, rim, range rings and crosshair.
  ring(layer, cx, cy, DISC_R + 4, 6, COL_BEAM, LV_OPA_20);   // soft glow round the rim
  fillCircle(layer, cx, cy, DISC_R, COL_DISC, LV_OPA_80);
  ring(layer, cx, cy, DISC_R, 2, COL_BEAM, LV_OPA_80);
  for (int r : ZONE_RADIUS) ring(layer, cx, cy, r, 1, COL_BEAM, LV_OPA_20);
  line(layer, cx - DISC_R + 6, cy, cx + DISC_R - 6, cy, 1, COL_BEAM, LV_OPA_10);
  line(layer, cx, cy - DISC_R + 6, cx, cy + DISC_R - 6, 1, COL_BEAM, LV_OPA_10);

  // Beam: a trail of thin sectors that fades behind the leading edge.
  const float sweep = sweepAngle(now);
  lv_draw_arc_dsc_t trail;
  lv_draw_arc_dsc_init(&trail);
  trail.center = { cx, cy };
  trail.radius = DISC_R - 2;
  trail.width = DISC_R - 2;                   // full width = a filled sector
  trail.color = COL_BEAM;
  for (int k = 0; k < 8; k++) {
    float end = sweep - k * 8.0f, start = end - 8.0f;
    trail.start_angle = start < 0 ? start + 360.0f : start;
    trail.end_angle = end < 0 ? end + 360.0f : end;
    trail.opa = static_cast<lv_opa_t>(150 - k * 18);
    lv_draw_arc(layer, &trail);
  }
  const float rad = sweep * static_cast<float>(DEG_TO_RAD);
  line(layer, cx, cy, cx + static_cast<int>(lroundf(cosf(rad) * (DISC_R - 3))),
       cy + static_cast<int>(lroundf(sinf(rad) * (DISC_R - 3))), 3, COL_BEAM_HOT, LV_OPA_COVER);

  // Two pulses leave your pet in turn.
  for (int k = 0; k < 2; k++) {
    uint32_t t = (now - openedAt + k * RIPPLE_MS / 2) % RIPPLE_MS;
    float p = static_cast<float>(t) / RIPPLE_MS;
    int r = SELF_SIZE / 2 + static_cast<int>(p * (DISC_R - SELF_SIZE / 2));
    ring(layer, cx, cy, r, 2, COL_BEAM, static_cast<lv_opa_t>((1.0f - p) * 110));
  }

  for (uint8_t i = 0; i < peerCount; i++) {
    const int px = cx + peerX[i], py = cy + peerY[i];
    // Ping: lights up as the beam crosses the pet, then fades over a quarter turn.
    float since = fmodf(sweep - peerAngle[i] + 360.0f, 360.0f);
    if (since < 90.0f) {
      float k = 1.0f - since / 90.0f;
      ring(layer, px, py, PEER_SIZE / 2 + 3 + static_cast<int>((1.0f - k) * 9), 2,
           COL_BEAM_HOT, static_cast<lv_opa_t>(k * 220));
      fillCircle(layer, px, py, PEER_SIZE / 2 + 4, COL_BEAM, static_cast<lv_opa_t>(k * 70));
    }
    // Arrival flash.
    uint32_t age = now - peerArrived[i];
    if (age < ARRIVE_MS) {
      float p = static_cast<float>(age) / ARRIVE_MS;
      ring(layer, px, py, PEER_SIZE / 2 + static_cast<int>(p * 22), 3, COL_GOLD,
           static_cast<lv_opa_t>((1.0f - p) * 255));
    }
  }

  // Link beam and halo on the selected pet.
  if (selected < peerCount) {
    const int px = cx + peerX[selected], py = cy + peerY[selected];
    float d = sqrtf(static_cast<float>(peerX[selected] * peerX[selected] + peerY[selected] * peerY[selected]));
    if (d > 1.0f) {
      float ux = peerX[selected] / d, uy = peerY[selected] / d;
      int from = SELF_SIZE / 2 + 2, to = static_cast<int>(d) - PEER_SIZE / 2 - 3;
      line(layer, cx + static_cast<int>(ux * from), cy + static_cast<int>(uy * from),
           cx + static_cast<int>(ux * to), cy + static_cast<int>(uy * to), 2, COL_GOLD, LV_OPA_80);
    }
    float pulse = 0.5f + 0.5f * sinf(static_cast<float>(now) / 160.0f);
    fillCircle(layer, px, py, PEER_SIZE / 2 + 5, COL_GOLD, static_cast<lv_opa_t>(120 + pulse * 80));
    ring(layer, px, py, PEER_SIZE / 2 + 8 + static_cast<int>(pulse * 2), 2, COL_GOLD,
         static_cast<lv_opa_t>(90 + pulse * 100));
  }

  // Wave: two gold shockwaves to the edge of the screen.
  if (waveAt) {
    for (int k = 0; k < 2; k++) {
      int32_t t = static_cast<int32_t>(now - waveAt) - k * 160;
      if (t < 0 || t >= static_cast<int32_t>(WAVE_MS)) continue;
      float p = static_cast<float>(t) / WAVE_MS;
      int r = SELF_SIZE / 2 + static_cast<int>(p * (WAVE_REACH - SELF_SIZE / 2));
      ring(layer, cx, cy, r, k ? 2 : 5, COL_GOLD, static_cast<lv_opa_t>((1.0f - p) * (k ? 150 : 255)));
    }
  }
}

void frameTick(lv_timer_t*) {
  if (!radar || lv_screen_active() != nearbyScr) return;
  const uint32_t now = millis();
  if (waveAt) {
    // Bump each pet as the front reaches it.
    int r = SELF_SIZE / 2 + static_cast<int>(static_cast<float>(now - waveAt) / WAVE_MS * (WAVE_REACH - SELF_SIZE / 2));
    for (uint8_t i = 0; i < peerCount; i++) {
      int d = static_cast<int>(sqrtf(static_cast<float>(peerX[i] * peerX[i] + peerY[i] * peerY[i])));
      if (!(waveHit & (1u << i)) && r >= d) { waveHit |= 1u << i; uiNudge(buddies[i], -7); }
    }
    if (now - waveAt > WAVE_MS + 200) { waveAt = 0; lv_obj_invalidate(radar); return; }
    lv_obj_invalidate(radar);                 // the shockwave crosses the whole screen
    return;
  }
  lv_area_t c, disc;
  lv_obj_get_coords(radar, &c);
  const int pad = PEER_SIZE / 2 + 32;         // pings and arrival flashes can leave the disc
  disc = { c.x1 + CENTER_X - DISC_R - pad, c.y1 + CENTER_Y - DISC_R - pad,
           c.x1 + CENTER_X + DISC_R + pad, c.y1 + CENTER_Y + DISC_R + pad };
  lv_obj_invalidate_area(radar, &disc);
}

void refreshPeers() {
  if (!nearbyScr) return;
  peerCount = nearbyCopyPeers(peers, kNearbyMaxPeers);
  if (selected > peerCount) selected = peerCount;
  const uint32_t now = millis();

  for (uint8_t i = 0; i < kNearbyMaxPeers; i++) {
    lv_obj_set_hidden(buddies[i], i >= peerCount);
    if (i >= peerCount) continue;
    // Past five pets the inner rings would overlap, so everyone moves out.
    int radius = peerCount > 5 ? ZONE_RADIUS[2] : ZONE_RADIUS[nearbyZone(peers[i].rssi)];
    float deg = -90.0f + 360.0f * i / peerCount + 18.0f;   // off the beam's start
    float angle = deg * static_cast<float>(DEG_TO_RAD);
    peerX[i] = static_cast<int16_t>(lroundf(cosf(angle) * radius));
    peerY[i] = static_cast<int16_t>(lroundf(sinf(angle) * radius));
    peerAngle[i] = fmodf(deg + 360.0f, 360.0f);
    lv_obj_set_pos(buddies[i], CENTER_X + peerX[i] - PEER_SIZE / 2, CENTER_Y + peerY[i] - PEER_SIZE / 2);
    uiBuddyStage(buddies[i], peers[i].stage);
    if (i >= shownCount) { peerArrived[i] = now; uiPopIn(buddies[i], -12); }
  }
  shownCount = peerCount;
  bool one = selected < peerCount;
  lv_obj_set_hidden(allBtn, peerCount == 0);
  lv_obj_set_style_bg_color(allBtn, one ? UI_COL_PRIMARY : UI_COL_REWARD, 0);

  char buf[48];
  bool off = !nearbyIsDemo() && !nearbyRadioEnabled();
  if (off || !peerCount) strlcpy(buf, "Nearby", sizeof(buf));
  else snprintf(buf, sizeof(buf), peerCount == 1 ? "%u pet nearby%s" : "%u pets nearby%s",
                static_cast<unsigned>(peerCount), nearbyIsDemo() ? " (demo)" : "");
  lv_label_set_text(titleLabel, buf);

  if (off) strlcpy(buf, "Radio is off", sizeof(buf));
  else if (peerCount == 0) strlcpy(buf, "Scanning...", sizeof(buf));
  else if (!one) strlcpy(buf, "Everyone", sizeof(buf));
  else snprintf(buf, sizeof(buf), "Pet %03X, %s", static_cast<unsigned>(peers[selected].id & 0xFFF),
                nearbyZone(peers[selected].rssi) == 0 ? "right here"
                : (nearbyZone(peers[selected].rssi) == 1 ? "close by" : "further away"));
  lv_label_set_text(selectedLabel, buf);
}

void buildNearbyScreen() {
  nearbyScr = lv_obj_create(nullptr);
  uiScene(nearbyScr, sky::Scene::LIST);

  radar = uiBox(nearbyScr, 240, 240);
  lv_obj_set_pos(radar, 0, 0);
  lv_obj_set_clickable(radar, false);
  lv_obj_add_event_cb(radar, radarDraw, LV_EVENT_DRAW_MAIN, nullptr);

  titleLabel = uiLabel(nearbyScr, &dm_sans_16, UI_COL_TEXT);
  lv_obj_align(titleLabel, LV_ALIGN_TOP_MID, 0, 10);
  selectedLabel = uiLabelBox(nearbyScr, &dm_sans_12, UI_COL_MUTED, 164);
  lv_obj_align(selectedLabel, LV_ALIGN_TOP_MID, 0, 31);

  self = uiBuddy(nearbyScr, SELF_SIZE);
  uiBuddyStage(self, static_cast<uint8_t>(g_ui.pet->state()));
  lv_obj_set_pos(self, CENTER_X - SELF_SIZE / 2, CENTER_Y - SELF_SIZE / 2);

  for (uint8_t i = 0; i < kNearbyMaxPeers; i++) buddies[i] = uiBuddy(nearbyScr, PEER_SIZE);

  allBtn = uiButton(nearbyScr, "Wave at all", 94);
  lv_obj_set_height(allBtn, 20);
  lv_obj_set_style_text_font(lv_obj_get_child(allBtn, 0), &dm_sans_12, 0);
  lv_obj_align(allBtn, LV_ALIGN_TOP_MID, 0, 184);

  uiSceneHint(nearbyScr, "wave");
  openedAt = millis();
  shownCount = 0;
  waveAt = 0;
  frameTimer = lv_timer_create(frameTick, FRAME_MS, nullptr);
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
  if (frameTimer) { lv_timer_delete(frameTimer); frameTimer = nullptr; }
  for (uint8_t i = 0; i < kNearbyMaxPeers; i++) buddies[i] = nullptr;
  nearbyScr = titleLabel = selectedLabel = radar = self = allBtn = nullptr;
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
  waveAt = millis();
  waveHit = 0;
  g_ui.pet->react(PetReaction::REACT_DANCE, millis() / 1000.0f);
}

void uiScreenNearbyTick() {
  if (uiScreenNearbyActive()) refreshPeers();
}
