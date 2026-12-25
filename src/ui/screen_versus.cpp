/*
  screen_versus.cpp — two-player games between two devices over BLE.

  Rally      a ball flies from one screen to the other; turn to catch it.
             Three misses lose.
  Tap duel   both wait for GO, fastest push wins.
  Spin race  turn the crown until your ring closes.

  games/link.h keeps the two in step, nearby.cpp is the radio. Duel and race
  compare times measured on each device, so radio delay never decides them.
*/

#include "ui_internal.h"
#include "feedback.h"
#include "../nearby.h"
#include "../games/arena.h"
#include "../games/link.h"

#include <math.h>

namespace {

enum class Vs : uint8_t { Blocked, Finding, Ready, Countdown, DuelWait, DuelGo, SpinGo, Rally, Waiting, Result, Lost };
enum class Ball : uint8_t { Away, Serve, In, Out };

#ifdef FINAGOTCHI_PCB_V1
const char* const PUSH_WORD = "Push";
const char* const LEAVE_HINT = "Hold to leave";
#else
const char* const PUSH_WORD = "Hold left";
const char* const LEAVE_HINT = "Right to leave";
#endif

const char* const NAMES[vs::GAME_COUNT] = { "Rally", "Tap duel", "Spin race" };
constexpr uint32_t COUNT_MS = 700;
constexpr uint32_t DUEL_LIMIT_MS = 1500;
constexpr uint32_t SPIN_LIMIT_MS = 20000;
#ifdef FINAGOTCHI_PCB_V1
constexpr uint8_t SPIN_STEPS = 80;            // about two turns of the crown
#else
constexpr uint8_t SPIN_STEPS = 24;            // presses
#endif
constexpr uint16_t SPIN_UNFINISHED = 10000;   // + percent left; still "lower wins"
constexpr uint32_t RESULT_HOLD_MS = 900;      // a late push doesn't skip the result
constexpr uint32_t BACK_MS = 320;             // a returned ball leaving the screen
constexpr int PADDLE_R = static_cast<int>(arena::RIM) + 6;
constexpr int PADDLE_W = 7;
constexpr int BALL = static_cast<int>(arena::BALL_R);
constexpr float PORTAL_Y = -74.0f;            // where their pet sits

lv_obj_t* versusScr;
lv_obj_t* layer;              // paddle, ball and rings
lv_obj_t* titleLabel;
lv_obj_t* bigLabel;
lv_obj_t* infoLabel;
lv_obj_t* friendPet;
lv_timer_t* tickTimer;

vs::Link pairLink;
vs::Game game = vs::Game::RALLY;
Vs state = Vs::Finding;
uint32_t since = 0;           // when this state began
uint32_t goAt = 0;
uint8_t wins = 0, losses = 0;
uint8_t steps = 0;
bool shown = false;           // the screen has been on the panel
uint8_t lastCount = 0;
bool left = false;            // goodbye already sent
bool rematchOffered = false;

Ball ball = Ball::Away;
float paddle = 90.0f;
float target = 90.0f;
float hitPaddle = 90.0f;
float ballX = 0, ballY = 0, fromX = 0, fromY = 0;
uint32_t flightAt = 0, flightMs = 0;

void say(const char* big, const char* info) {
  lv_label_set_text(bigLabel, big);
  lv_label_set_text(infoLabel, info);
}

void hint(const char* action) {
  if (!action) { uiSceneHintText(versusScr, "", ""); return; }
  char first[28];
  if (action[0]) snprintf(first, sizeof(first), "%s to %s", PUSH_WORD, action);
  else strlcpy(first, LEAVE_HINT, sizeof(first));
  uiSceneHintText(versusScr, first, action[0] ? LEAVE_HINT : "");
}

void showTitle() {
  char buf[24];
  if (game == vs::Game::RALLY && (state == Vs::Rally || state == Vs::Result))
    snprintf(buf, sizeof(buf), "%u : %u", pairLink.theirMisses(), pairLink.myMisses());
  else if (game != vs::Game::RALLY && (wins || losses))
    snprintf(buf, sizeof(buf), "%u : %u", wins, losses);
  else
    strlcpy(buf, NAMES[static_cast<int>(game)], sizeof(buf));
  if (strcmp(lv_label_get_text(titleLabel), buf) != 0) lv_label_set_text(titleLabel, buf);
}

void offerServe() {
  char buf[24];
  snprintf(buf, sizeof(buf), "%s to serve", PUSH_WORD);
  lv_label_set_text(infoLabel, buf);
}

void enter(Vs next) {
  state = next;
  since = millis();
  rematchOffered = false;
  lv_obj_set_style_text_font(bigLabel, &dm_sans_44, 0);
  uiSceneDotsChase(versusScr, next == Vs::Finding || next == Vs::Waiting || next == Vs::Ready);
  lv_obj_invalidate(layer);
  switch (next) {
    case Vs::Blocked:
      lv_obj_set_hidden(friendPet, true);
      say("", nearbyRadioEnabled() ? "Close the phone app to play a friend" : "The radio is off");
      hint("");
      break;
    case Vs::Finding: {
      lv_obj_set_hidden(friendPet, true);
      char buf[72];
      snprintf(buf, sizeof(buf), "Looking for a friend. Open %s on theirs.", NAMES[static_cast<int>(game)]);
      say("", buf);
      hint("");
      break;
    }
    case Vs::Ready:    say("", "Waiting for your friend"); hint(""); break;
    case Vs::Countdown: lastCount = 0; say("", ""); hint(nullptr); break;
    case Vs::DuelWait:
      goAt = since + 1500 + (pairLink.out().match * 131u + pairLink.out().round * 977u) % 2500u;
      say("", "Wait for it...");
      hint(nullptr);
      break;
    case Vs::DuelGo:
      lv_obj_set_style_text_color(bigLabel, UI_COL_REWARD, 0);
      say("GO!", "");
      feedback::chime();
      break;
    case Vs::SpinGo:
      steps = 0;
      say("0%", "Spin the crown!");
      feedback::chime();
      break;
    case Vs::Rally:
      lv_obj_set_hidden(friendPet, false);
      ball = pairLink.holdsBall() ? Ball::Serve : Ball::Away;
      paddle = 90.0f;
      say("", "");
      if (ball == Ball::Serve) offerServe();
      hint(nullptr);             // the paddle owns the bottom of the screen
      break;
    case Vs::Waiting:
      say("", "Done! Waiting for them");
      if (game == vs::Game::SPIN) hint(nullptr); else hint("");
      break;
    case Vs::Result:  ball = Ball::Away; hint("play again"); break;
    case Vs::Lost:
      lv_obj_set_hidden(friendPet, true);
      say("", "Your friend left");
      hint("search again");
      break;
  }
  if (next != Vs::DuelGo) lv_obj_set_style_text_color(bigLabel, UI_COL_TEXT, 0);
  showTitle();
}

void begin() {
  left = false;
  nearbyGameBegin();
  wins = losses = 0;
  pairLink.start(nearbyId(), game, static_cast<uint8_t>(esp_random()),
                 static_cast<uint8_t>(g_ui.pet->state()), millis());
  enter(Vs::Finding);
}

void finishRound(uint16_t result, const char* why = nullptr) {
  pairLink.submit(result);
  enter(Vs::Waiting);
  if (why) lv_label_set_text(infoLabel, why);
}

void describe(uint16_t result, char* buf, size_t n) {
  if (result == vs::FOUL) strlcpy(buf, "foul", n);
  else if (game == vs::Game::DUEL) snprintf(buf, n, "%u ms", result);
  else if (result >= SPIN_UNFINISHED) snprintf(buf, n, "%u%%", 100 - (result - SPIN_UNFINISHED));
  else snprintf(buf, n, "%u.%u s", result / 100, result / 10 % 10);
}

void showOutcome(bool won, bool draw, const char* detail) {
  enter(Vs::Result);
  lv_obj_set_style_text_font(bigLabel, &dm_sans_28, 0);
  say(draw ? "Draw" : won ? "You win!" : "They win", detail);
  uiPopIn(bigLabel, 10);
  if (won) {
    g_ui.pet->react(PetReaction::REACT_DANCE, millis() / 1000.0f);
    feedback::fanfare();
  } else {
    feedback::back();
  }
  Serial.printf("VS: %s %s\n", NAMES[static_cast<int>(game)], draw ? "draw" : won ? "won" : "lost");
}

void judge() {
  const uint16_t mine = pairLink.out().result, theirs = pairLink.theirResult();
  const bool draw = mine == theirs, won = mine < theirs;
  if (!draw) { if (won) wins++; else losses++; }
  char a[10], b[10], line[32];
  describe(mine, a, sizeof(a));
  describe(theirs, b, sizeof(b));
  snprintf(line, sizeof(line), "You %s, them %s", a, b);
  showOutcome(won, draw, line);
}

// --- rally ----------------------------------------------------------------------

void placeBall(float x, float y) {
  uiArenaTouchBall(layer, ballX, ballY, BALL);
  ballX = x;
  ballY = y;
  uiArenaTouchBall(layer, ballX, ballY, BALL);
}

void sendBack(uint32_t now) {
  ball = Ball::Out;
  hitPaddle = paddle;
  fromX = ballX;
  fromY = ballY;
  flightAt = now;
  lv_label_set_text(infoLabel, "");
}

void rallyTick(uint32_t now) {
  showTitle();
  if (pairLink.myMisses() >= vs::RALLY_LOSE_AT || pairLink.theirMisses() >= vs::RALLY_LOSE_AT) {
    const bool won = pairLink.myMisses() < vs::RALLY_LOSE_AT;
    showOutcome(won, false, won ? "Great rally" : "Get them back");
    return;
  }
  uint8_t aim;
  if (ball == Ball::Away) {
    if (pairLink.takeBall(aim)) {
      ball = Ball::In;
      target = arena::rallyAngle(aim);
      flightAt = now;
      flightMs = arena::rallyFlightMs(pairLink.out().sent + pairLink.peer().sent);
      ballX = 0;
      ballY = PORTAL_Y;
      uiNudge(friendPet, 6);
    }
  } else if (ball == Ball::Serve) {
    const float rad = paddle * static_cast<float>(DEG_TO_RAD);
    placeBall(cosf(rad) * (arena::RIM - 14), sinf(rad) * (arena::RIM - 14));
  } else if (ball == Ball::In) {
    const float t = static_cast<float>(now - flightAt) / flightMs;
    const float rad = target * static_cast<float>(DEG_TO_RAD);
    const float endX = cosf(rad) * (arena::RIM - BALL), endY = sinf(rad) * (arena::RIM - BALL);
    if (t < 1.0f) {
      placeBall(endX * t, PORTAL_Y + (endY - PORTAL_Y) * t);
    } else if (arena::rallyCaught(target, paddle)) {
      placeBall(endX, endY);
      feedback::click();
      sendBack(now);
    } else {
      pairLink.miss();
      feedback::back();
      uiArenaTouchBall(layer, ballX, ballY, BALL);
      ball = Ball::Serve;
      offerServe();
    }
  } else {   // Out
    const float t = static_cast<float>(now - flightAt) / BACK_MS;
    if (t < 1.0f) {
      placeBall(fromX * (1 - t), fromY + (PORTAL_Y - fromY) * t);
    } else {
      uiArenaTouchBall(layer, ballX, ballY, BALL);
      ball = Ball::Away;
      const int jitter = static_cast<int>(esp_random() % 25) - 12;
      pairLink.pass(arena::rallyReturn(target, hitPaddle, jitter));
      uiNudge(friendPet, -6);
    }
  }
}

// --- loop -----------------------------------------------------------------------

void drawLayer(lv_event_t* e) {
  lv_layer_t* l = uiArenaLayer(e);
  if (game == vs::Game::RALLY && state == Vs::Rally) {
    uiArenaArc(l, 0, 360, PADDLE_R - 2, 2, UI_COL_PRIMARY, LV_OPA_20);
    uiArenaArc(l, paddle - arena::RALLY_HALF, paddle + arena::RALLY_HALF, PADDLE_R, PADDLE_W,
               UI_COL_REWARD, LV_OPA_COVER);
    if (ball != Ball::Away) uiArenaBall(l, ballX, ballY, BALL);
  } else if (game == vs::Game::SPIN && (state == Vs::SpinGo || state == Vs::Waiting)) {
    const float mine = pairLink.out().progress * 3.6f, theirs = pairLink.theirProgress() * 3.6f;
    uiArenaArc(l, 0, 360, 117, 7, UI_COL_PRIMARY, LV_OPA_20);
    uiArenaArc(l, 0, 360, 108, 4, UI_COL_PRIMARY, LV_OPA_20);
    if (mine > 0) uiArenaArc(l, 270, 270 + mine, 117, 7, UI_COL_REWARD, LV_OPA_COVER);
    if (theirs > 0) uiArenaArc(l, 270, 270 + theirs, 108, 4, UI_COL_PRIMARY, LV_OPA_COVER);
  }
}

void leaveNow() {
  pairLink.stop();
  uint8_t data[vs::PACKET_SIZE];
  vs::encode(pairLink.out(), data);
  nearbyGameSend(data);       // goodbye
  nearbyGameEnd();
}

void tick(lv_timer_t*) {
  if (!versusScr) return;
  if (lv_screen_active() != versusScr) {
    if (!shown) return;                 // still sliding in
    if (!left) { leaveNow(); left = true; }     // something else took the screen
    if (lv_display_get_screen_prev(nullptr) == versusScr) return;   // still sliding out
    lv_obj_t* old = versusScr;
    uiScreenVersusFreed();
    lv_obj_delete_async(old);
    return;
  }
  shown = true;
  const uint32_t now = millis();
  ui::keepAwake();

  if (!nearbyGameAvailable()) {
    if (state != Vs::Blocked) enter(Vs::Blocked);
    return;
  }
  if (state == Vs::Blocked) { begin(); return; }

  uint8_t data[vs::PACKET_SIZE];
  vs::Packet packet;
  while (nearbyGameRead(data))
    if (vs::decode(data, sizeof(data), packet)) pairLink.receive(packet, now);
  pairLink.update(now);
  if (pairLink.phase() == vs::Phase::LOST && state != Vs::Lost) enter(Vs::Lost);
  if (state == Vs::Finding && pairLink.phase() == vs::Phase::PAIRED) {
    uiBuddyStage(friendPet, pairLink.peer().stage);
    lv_obj_set_hidden(friendPet, false);
    uiPopIn(friendPet, -12);
    feedback::confirm();
    enter(Vs::Ready);
  }

  switch (state) {
    case Vs::Ready:
      if (pairLink.bothReady()) enter(Vs::Countdown);
      break;
    case Vs::Countdown: {
      const uint32_t n = (now - since) / COUNT_MS;
      if (n < 3) {
        if (lastCount != 3 - n) {
          lastCount = 3 - n;
          char buf[2] = { static_cast<char>('0' + lastCount), 0 };
          lv_label_set_text(bigLabel, buf);
          uiPopIn(bigLabel, 8);
          feedback::click();
        }
      } else if (game == vs::Game::RALLY) {
        enter(Vs::Rally);
      } else {
        enter(game == vs::Game::DUEL ? Vs::DuelWait : Vs::SpinGo);
      }
      break;
    }
    case Vs::DuelWait:
      if (static_cast<int32_t>(now - goAt) >= 0) enter(Vs::DuelGo);
      break;
    case Vs::DuelGo:
      if (now - goAt > DUEL_LIMIT_MS) finishRound(vs::FOUL, "Too slow! Waiting for them");
      break;
    case Vs::SpinGo: {
      static uint8_t seen = 0;
      if (pairLink.theirProgress() != seen) { seen = pairLink.theirProgress(); lv_obj_invalidate(layer); }
      if (now - since > SPIN_LIMIT_MS)
        finishRound(SPIN_UNFINISHED + 100 - pairLink.out().progress);
      break;
    }
    case Vs::Waiting:
      if (pairLink.theirResult() != vs::NONE) judge();
      else if (game == vs::Game::SPIN) lv_obj_invalidate(layer);
      break;
    case Vs::Result:
      if (!rematchOffered && pairLink.peer().round > pairLink.out().round) {
        rematchOffered = true;
        hint("rematch");
      }
      break;
    case Vs::Rally:
      rallyTick(now);
      break;
    default: break;
  }

  vs::encode(pairLink.out(), data);
  nearbyGameSend(data);
}

void build() {
  versusScr = lv_obj_create(nullptr);
  uiScene(versusScr, sky::Scene::LIST);
  layer = uiArena(versusScr, drawLayer);

  titleLabel = uiLabel(versusScr, &dm_sans_16, UI_COL_TEXT);
  lv_obj_align(titleLabel, LV_ALIGN_TOP_MID, 0, 20);
  friendPet = uiBuddy(versusScr, 28);
  lv_obj_set_pos(friendPet, 106, 40);
  bigLabel = uiLabel(versusScr, &dm_sans_44, UI_COL_TEXT);
  lv_obj_align(bigLabel, LV_ALIGN_TOP_MID, 0, 84);
  infoLabel = uiLabelBox(versusScr, &dm_sans_14, UI_COL_TEXT, 168);
  lv_label_set_long_mode(infoLabel, LV_LABEL_LONG_WRAP);
  lv_obj_set_height(infoLabel, LV_SIZE_CONTENT);
  lv_obj_align(infoLabel, LV_ALIGN_TOP_MID, 0, 138);

  uiSceneHint(versusScr, "play");
  tickTimer = lv_timer_create(tick, 30, nullptr);
  shown = false;
}

}  // namespace

void uiScreenVersusShow(uint8_t which) {
  game = static_cast<vs::Game>(which % vs::GAME_COUNT);
  if (!versusScr) build();
  uiGroupSet(nullptr, 0, false);
  begin();
  const bool fromGames = g_ui.gamesScreen && lv_screen_active() == g_ui.gamesScreen;
  lv_screen_load_anim(versusScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, fromGames);
  if (fromGames) uiScreenGamesFreed();
}

void uiScreenVersusFreed() {
  if (tickTimer) { lv_timer_delete(tickTimer); tickTimer = nullptr; }
  versusScr = layer = titleLabel = bigLabel = infoLabel = friendPet = nullptr;
}

bool uiScreenVersusActive() {
  return versusScr && lv_screen_active() == versusScr;
}

bool uiVersusPlaying() {
  return uiScreenVersusActive() && (state == Vs::Rally || state == Vs::SpinGo);
}

bool uiVersusQuiet() {
  return uiVersusPlaying();
}

void uiScreenVersusTurn(int direction) {
  if (state == Vs::Rally) {
    uiArenaTouchArc(layer, paddle, arena::RALLY_HALF, PADDLE_R, PADDLE_W);
    paddle -= direction * arena::RALLY_STEP;      // turn right, move right
#ifdef FINAGOTCHI_PCB_V1
    if (paddle < arena::RALLY_MIN) paddle = arena::RALLY_MIN;
#else
    if (paddle < arena::RALLY_MIN) paddle = arena::RALLY_MAX;   // one button: wrap
#endif
    if (paddle > arena::RALLY_MAX) paddle = arena::RALLY_MAX;
    uiArenaTouchArc(layer, paddle, arena::RALLY_HALF, PADDLE_R, PADDLE_W);
  } else if (state == Vs::SpinGo && steps < SPIN_STEPS) {
    steps++;
    const uint8_t percent = steps * 100 / SPIN_STEPS;
    pairLink.setProgress(percent);
    if (steps % (SPIN_STEPS / 8) == 0) feedback::click();
    char buf[8];
    snprintf(buf, sizeof(buf), "%u%%", percent);
    lv_label_set_text(bigLabel, buf);
    lv_obj_invalidate(layer);
    if (steps >= SPIN_STEPS) finishRound(static_cast<uint16_t>((millis() - since) / 10));
  }
}

void uiScreenVersusActivate() {
  switch (state) {
    case Vs::DuelWait: finishRound(vs::FOUL, "Too soon! Waiting for them"); break;
    case Vs::DuelGo: {
      const uint32_t ms = millis() - goAt;
      finishRound(static_cast<uint16_t>(ms));
      break;
    }
    case Vs::Rally:
      if (ball == Ball::Serve) { target = paddle; sendBack(millis()); }
      break;
    case Vs::Result:
      if (millis() - since < RESULT_HOLD_MS) break;
      pairLink.nextRound();
      enter(Vs::Ready);
      break;
    case Vs::Lost: begin(); break;
    default: break;
  }
}

void uiScreenVersusBack() {
  if (!versusScr) return;
  leaveNow();
  uiScreenGamesShowFriends(static_cast<uint8_t>(game));
}
