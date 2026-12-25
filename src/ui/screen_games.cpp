/*
  screen_games.cpp — games with your pet.

  Orbit: turn the paddle round the rim to keep the ball in; push jumps across.
  Catch treats: move under the falling cookies; gold ones count three, rocks
  cost a heart, push dashes. 30 seconds, three hearts.
  Quick tap: push when GO appears; false starts and reaction time are scored.
  Dance party: turn quickly to fill the bar before the 15 seconds are up.
  Play a friend: two devices (screen_versus.cpp).

  The lobby and games share one lazy screen. Back returns to the lobby, then
  to the menu; leaving the screen frees its widgets and timer. Crown detent
  clicks come from input.cpp, wins and catches add their own short feedback.
*/

#include "ui_internal.h"
#include "feedback.h"
#include "../nearby.h"
#include "../games/arena.h"
#include "../games/scores.h"

#include <math.h>

namespace {

enum class GameMode : uint8_t {
  Lobby,
  OrbitPlay,
  OrbitEnd,
  CatchPlay,
  CatchEnd,
  ReactionWait,
  ReactionGo,
  ReactionEnd,
  DancePlay,
  DanceEnd,
};

#ifdef FINAGOTCHI_PCB_V1
const char* const MOVE_HINT = "Turn to move";
const char* const DANCE_HINT = "Turn fast to dance";
const char* const LEAVE_HINT = "Hold to go back";
const char* const GO_TEXT = "Push!";
#else
const char* const MOVE_HINT = "Left to move";
const char* const DANCE_HINT = "Tap left to dance";
const char* const LEAVE_HINT = "Right to go back";
const char* const GO_TEXT = "Hold left!";
#endif

struct GameDef {
  const char* name;
  const char* about;
  const lv_image_dsc_t* icon;
};

constexpr uint8_t GAME_COUNT = 5;
constexpr uint8_t GAME_ORBIT = 0;
constexpr uint8_t GAME_CATCH = 1;
constexpr uint8_t GAME_REACTION = 2;
constexpr uint8_t GAME_DANCE = 3;
constexpr uint8_t GAME_FRIEND = 4;
const GameDef GAMES[GAME_COUNT] = {
  { "Orbit",         "Keep the ball in",           &icon_star },
  { "Catch treats",  "Grab cookies, dodge rocks",  &icon_feed },
  { "Quick tap",     "How fast can you push?",     &icon_bolt },
  { "Dance party",   "Fill the bar in 15 seconds", &icon_note },
  { "Play a friend", "Two devices, side by side",  &icon_nearby },
};
constexpr uint8_t FRIEND_COUNT = 3;          // same order as vs::Game
const GameDef FRIEND_GAMES[FRIEND_COUNT] = {
  { "Rally",     "One ball, two screens",   &icon_play },
  { "Tap duel",  "Fastest push wins",             &icon_bolt },
  { "Spin race", "Close your ring first",         &icon_note },
};

constexpr int32_t ROW_W = 188;
constexpr int32_t ROW_H = 46;
constexpr int32_t ROW_GAP = 4;
constexpr uint32_t CATCH_ROUND_MS = 30000;
constexpr uint32_t DANCE_ROUND_MS = 15000;

// Catch: everything stays between these, or the round edge would hide it.
constexpr int CATCH_LEFT = 40;
constexpr int CATCH_RIGHT = 200;
#ifdef FINAGOTCHI_PCB_V1
constexpr int CATCH_STEP = 13;       // two steps per crown detent
constexpr int DASH_STEPS = 4;
#else
constexpr int CATCH_STEP = 26;       // one step per press
constexpr int DASH_STEPS = 2;
#endif
constexpr int CATCH_REACH = 34;
constexpr int CATCHER = 38;
constexpr int CATCH_GROUND = 208;   // in the cloud, just above the hint
constexpr int CATCH_Y = CATCH_GROUND - CATCHER;
constexpr int TREAT_HALF = 12;
constexpr int STAR_HALF = 8;          // 16 px icon, drawn 1.5x
constexpr uint32_t RESULT_HOLD_MS = 900;   // a late push doesn't skip the result
constexpr int TREAT_START = 74;
constexpr int TREAT_SPEED_MAX = 7;
constexpr int ORBIT_R = static_cast<int>(arena::RIM) + 6;
constexpr int ORBIT_W = 7;
constexpr int ORBIT_BALL = static_cast<int>(arena::BALL_R);

enum class Treat : uint8_t { Cookie, Gold, Rock };

lv_obj_t* gamesScr;
lv_obj_t* titleLabel;
lv_obj_t* aboutLabel;         // lobby: what the focused game is
lv_obj_t* lobbyList;
lv_obj_t* lobbyRow[GAME_COUNT];
lv_obj_t* lobbyIcon[GAME_COUNT];
lv_obj_t* lobbyName[GAME_COUNT];
lv_obj_t* petCanvas;
lv_obj_t* resultLabel;        // on the cloud, under the pet
lv_obj_t* goBubble;
lv_obj_t* catcher;
lv_obj_t* treat;
lv_obj_t* hearts[3];
lv_obj_t* clockLabel;
lv_obj_t* energyBar;
lv_obj_t* rock;
lv_obj_t* orbitLayer;
lv_obj_t* orbitScore;
lv_obj_t* orbitHelp;
lv_timer_t* gameTimer;

arena::Orbit orbit;
Treat treatKind = Treat::Cookie;
bool friendList = false;      // the lobby is showing the two-player games
int lastMove = 1;             // which way a dash goes
uint32_t orbitAt = 0;
uint32_t endedAt = 0;         // when the last Orbit or Catch round finished

GameMode mode = GameMode::Lobby;
uint8_t lobbySelected = 0;
uint32_t deadline = 0;
uint32_t goAt = 0;
uint32_t lastDecay = 0;
uint32_t lastDanceMove = 0;
int catcherX = 120;
int treatX = 120;
int treatY = TREAT_START;
uint8_t catchScore = 0;
uint8_t catchMisses = 0;
uint8_t danceEnergy = 0;

// Every mode starts from a clean screen and shows only what it needs.
void clearStage(sky::Scene kind) {
  bool stage = kind == sky::Scene::STAGE;
  uiSceneKind(gamesScr, kind);
  uiSceneDots(gamesScr, UiDots::Right, 0, 0);
  lv_obj_set_hidden(petCanvas, !stage);
  lv_obj_set_hidden(resultLabel, !stage);
  lv_obj_set_hidden(lobbyList, true);
  lv_obj_set_hidden(aboutLabel, true);
  lv_obj_set_hidden(goBubble, true);
  lv_obj_set_hidden(catcher, true);
  lv_obj_set_hidden(treat, true);
  lv_obj_set_hidden(clockLabel, true);
  lv_obj_set_hidden(energyBar, true);
  lv_obj_set_hidden(rock, true);
  lv_obj_set_hidden(orbitLayer, true);
  lv_obj_set_hidden(orbitScore, true);
  lv_obj_set_hidden(orbitHelp, true);
  lv_obj_set_hidden(titleLabel, false);
  for (lv_obj_t* h : hearts) lv_obj_set_hidden(h, true);
  lv_obj_align(titleLabel, LV_ALIGN_TOP_MID, 0, stage ? 18 : 11);
  lv_label_set_text(resultLabel, "");
}

void setClock(lv_obj_t* label, const char* format) {
  char buf[16];
  uint32_t now = millis();
  uint32_t left = static_cast<int32_t>(deadline - now) > 0 ? deadline - now : 0;
  snprintf(buf, sizeof(buf), format, static_cast<unsigned long>((left + 999) / 1000));
  if (strcmp(lv_label_get_text(label), buf) != 0) lv_label_set_text(label, buf);
}

void showResult(const char* title, const char* result) {
  clearStage(sky::Scene::STAGE);
  lv_label_set_text(titleLabel, title);
  lv_label_set_text(resultLabel, result);
  uiPopIn(resultLabel, 10);
  uiSceneHintAction(gamesScr, "play again");
}

// --- lobby -----------------------------------------------------------------------

uint8_t indexOf(lv_obj_t* obj) {
  return static_cast<uint8_t>(reinterpret_cast<intptr_t>(lv_obj_get_user_data(obj)));
}

// "Play a friend" is last, and left out on boards built without the radio.
uint8_t listCount() {
  if (friendList) return FRIEND_COUNT;
  return nearbyRadioEnabled() ? GAME_COUNT : GAME_COUNT - 1;
}
const GameDef& listGame(uint8_t i) { return friendList ? FRIEND_GAMES[i] : GAMES[i]; }

void showAbout(uint8_t i) {
  uint16_t best = 0;
  if (!friendList && i == GAME_ORBIT) best = gameBest(GameScore::ORBIT);
  if (!friendList && i == GAME_CATCH) best = gameBest(GameScore::CATCH);
  if (!best) { lv_label_set_text(aboutLabel, listGame(i).about); return; }
  char buf[24];
  snprintf(buf, sizeof(buf), "Your best: %u", best);
  lv_label_set_text(aboutLabel, buf);
}

void lobbyFocused(lv_event_t* e) {
  uint8_t i = indexOf(lv_event_get_target_obj(e));
  if (i >= listCount()) return;
  lobbySelected = i;
  lv_obj_set_style_text_color(lobbyName[i], UI_COL_INK, 0);
  uiBubbleFocus(lobbyRow[i], true);
  uiNudge(lobbyIcon[i], -4);
  showAbout(i);
  uiSceneDots(gamesScr, UiDots::Right, listCount(), i);
  int top = i ? i - 1 : 0;                       // keep a neighbour above
  if (top > listCount() - 3) top = listCount() - 3;
  lv_obj_scroll_to_y(lobbyList, top * (ROW_H + ROW_GAP), LV_ANIM_ON);
}

void lobbyDefocused(lv_event_t* e) {
  uint8_t i = indexOf(lv_event_get_target_obj(e));
  lv_obj_set_style_text_color(lobbyName[i], UI_COL_TEXT, 0);
  uiBubbleFocus(lobbyRow[i], false);
}

void showLobby() {
  mode = GameMode::Lobby;
  clearStage(sky::Scene::LIST);
  lv_obj_set_hidden(lobbyList, false);
  lv_obj_set_hidden(aboutLabel, false);
  lv_label_set_text(titleLabel, friendList ? "With a friend" : "Play");
  const uint8_t focus = lobbySelected < listCount() ? lobbySelected : 0;
  uiGroupSet(nullptr, 0, false);
  for (uint8_t i = 0; i < GAME_COUNT; i++) {
    lv_obj_set_hidden(lobbyRow[i], i >= listCount());
    if (i >= listCount()) continue;
    lv_image_set_src(lobbyIcon[i], listGame(i).icon);
    lv_label_set_text(lobbyName[i], listGame(i).name);
  }
  uiGroupSet(lobbyRow, listCount(), false);
  lv_group_focus_obj(lobbyRow[focus]);
  lv_obj_update_layout(lobbyList);
  uiSceneHintAction(gamesScr, friendList || focus != GAME_FRIEND ? "play" : "choose");
}

// --- orbit --------------------------------------------------------------------------

void drawOrbit(lv_event_t* e) {
  lv_layer_t* l = uiArenaLayer(e);
  uiArenaArc(l, 0, 360, ORBIT_R - 2, 2, UI_COL_PRIMARY, LV_OPA_20);
  uiArenaArc(l, orbit.paddle - arena::ORBIT_HALF, orbit.paddle + arena::ORBIT_HALF, ORBIT_R, ORBIT_W,
             UI_COL_REWARD, LV_OPA_COVER);
  uiArenaBall(l, orbit.x, orbit.y, ORBIT_BALL);
}

void orbitShowScore() {
  char buf[8];
  snprintf(buf, sizeof(buf), "%u", orbit.score);
  lv_label_set_text(orbitScore, buf);
}

void startOrbit() {
  mode = GameMode::OrbitPlay;
  uiGroupSet(nullptr, 0, false);
  clearStage(sky::Scene::LIST);
  orbit.start(esp_random());
  lv_obj_set_hidden(titleLabel, true);       // the paddle goes all the way round
  lv_obj_set_hidden(orbitLayer, false);
  lv_obj_set_hidden(orbitScore, false);
  lv_obj_set_hidden(orbitHelp, false);
  orbitShowScore();
  orbitAt = millis();
  uiSceneHintText(gamesScr, "", "");
  lv_obj_invalidate(orbitLayer);
}

void endOrbit() {
  mode = GameMode::OrbitEnd;
  endedAt = millis();
  char buf[20];
  snprintf(buf, sizeof(buf), orbit.score == 1 ? "%u bounce" : "%u bounces", orbit.score);
  const bool best = gameBestSave(GameScore::ORBIT, orbit.score);
  showResult(best ? "New best!" : "It got out", buf);
  if (best) {
    g_ui.pet->react(PetReaction::REACT_DANCE, millis() / 1000.0f);
    feedback::fanfare();
  } else {
    feedback::back();
  }
  Serial.printf("Game: orbit score=%u\n", orbit.score);
}

void orbitPaddle(int direction) {     // 0 = jump across
  uiArenaTouchArc(orbitLayer, orbit.paddle, arena::ORBIT_HALF, ORBIT_R, ORBIT_W);
  if (direction) orbit.turn(direction);
  else orbit.flip();
  uiArenaTouchArc(orbitLayer, orbit.paddle, arena::ORBIT_HALF, ORBIT_R, ORBIT_W);
}

void orbitTick(uint32_t now) {
  float dt = (now - orbitAt) / 1000.0f;
  orbitAt = now;
  if (dt > 0.06f) dt = 0.06f;
  uiArenaTouchBall(orbitLayer, orbit.x, orbit.y, ORBIT_BALL);
  if (orbit.step(dt)) {
    feedback::click();
    orbitShowScore();
    if (orbit.score >= 2) lv_obj_set_hidden(orbitHelp, true);
  }
  uiArenaTouchBall(orbitLayer, orbit.x, orbit.y, ORBIT_BALL);
  ui::keepAwake();
  if (orbit.over) endOrbit();
}

// --- catch treats ------------------------------------------------------------------

void moveCatcher(int direction) {
  if (direction) lastMove = direction;
  catcherX += direction * CATCH_STEP;
  if (catcherX < CATCH_LEFT) catcherX = CATCH_LEFT;
#ifdef FINAGOTCHI_PCB_V1
  if (catcherX > CATCH_RIGHT) catcherX = CATCH_RIGHT;
#else
  // One button only moves right, so past the edge it comes back on the left.
  if (catcherX >= CATCH_RIGHT + CATCH_STEP) catcherX = CATCH_LEFT;
  else if (catcherX > CATCH_RIGHT) catcherX = CATCH_RIGHT;
#endif
  lv_obj_set_pos(catcher, catcherX - CATCHER / 2, CATCH_Y);
}

void placeTreat() {
  const int half = treatKind == Treat::Gold ? STAR_HALF : TREAT_HALF;
  lv_obj_set_pos(treatKind == Treat::Rock ? rock : treat, treatX - half, treatY - half);
}

void spawnTreat() {
  const uint32_t roll = esp_random() % 20;
  treatKind = roll < 2 ? Treat::Gold : (roll < 6 && catchScore >= 4) ? Treat::Rock : Treat::Cookie;
  lv_obj_set_hidden(treat, treatKind == Treat::Rock);
  lv_obj_set_hidden(rock, treatKind != Treat::Rock);
  lv_image_set_src(treat, treatKind == Treat::Gold ? &icon_star : &icon_feed);
  lv_image_set_scale(treat, treatKind == Treat::Gold ? 384 : 256);
  treatX = CATCH_LEFT + static_cast<int>(esp_random() % (CATCH_RIGHT - CATCH_LEFT + 1));
  treatY = TREAT_START;
  placeTreat();
}

void catchScoreboard() {
  char buf[16];
  snprintf(buf, sizeof(buf), catchScore == 1 ? "%u treat" : "%u treats",
           static_cast<unsigned>(catchScore));
  lv_label_set_text(titleLabel, buf);
  for (uint8_t i = 0; i < 3; i++)
    lv_obj_set_style_image_opa(hearts[i], i < 3 - catchMisses ? LV_OPA_COVER : LV_OPA_20, 0);
}

void endCatch() {
  mode = GameMode::CatchEnd;
  endedAt = millis();
  char buf[16];
  strlcpy(buf, lv_label_get_text(titleLabel), sizeof(buf));   // "12 treats"
  const bool best = gameBestSave(GameScore::CATCH, catchScore);
  showResult(best ? "New best!" : catchScore >= 10 ? "Treat master" : catchScore ? "Nice catching" : "Try again", buf);
  g_ui.pet->react(PetReaction::REACT_JUMP, millis() / 1000.0f);
  feedback::chime();
  Serial.printf("Game: catch score=%u misses=%u\n", catchScore, catchMisses);
}

void startCatch() {
  mode = GameMode::CatchPlay;
  uiGroupSet(nullptr, 0, false);
  clearStage(sky::Scene::LIST);
  uiBuddyStage(catcher, static_cast<uint8_t>(g_ui.pet->state()));
  lv_obj_set_hidden(catcher, false);
  lv_obj_set_hidden(clockLabel, false);
  for (lv_obj_t* h : hearts) lv_obj_set_hidden(h, false);
  catcherX = 120;
  catchScore = 0;
  catchMisses = 0;
  moveCatcher(0);
  spawnTreat();
  catchScoreboard();
  deadline = millis() + CATCH_ROUND_MS;
  setClock(clockLabel, "%lus");
#ifdef FINAGOTCHI_PCB_V1
  uiSceneHintText(gamesScr, MOVE_HINT, "Push to dash");
#else
  uiSceneHintText(gamesScr, MOVE_HINT, "Hold left to dash");
#endif
}

// --- quick tap ----------------------------------------------------------------------

void endReaction(int32_t reactionMs) {
  mode = GameMode::ReactionEnd;
  if (reactionMs >= 0) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%ld ms", static_cast<long>(reactionMs));
    showResult(reactionMs < 250 ? "Lightning fast" :
               (reactionMs < 450 ? "Great reflexes" : "Good try"), buf);
    g_ui.pet->react(PetReaction::REACT_JUMP, millis() / 1000.0f);
    feedback::chime();
  } else if (reactionMs == -2) {
    showResult("Too soon", "Wait for GO");
    feedback::back();
  } else {
    showResult("Missed it", "Too slow");
    feedback::back();
  }
  Serial.printf("Game: reaction=%ldms\n", static_cast<long>(reactionMs));
}

void startReaction() {
  mode = GameMode::ReactionWait;
  uiGroupSet(nullptr, 0, false);
  clearStage(sky::Scene::STAGE);
  lv_label_set_text(titleLabel, "Quick tap");
  lv_label_set_text(resultLabel, "Wait for GO");
  deadline = millis() + 1500 + esp_random() % 2500;
  uiSceneHintText(gamesScr, LEAVE_HINT, "");
}

// --- dance party ---------------------------------------------------------------------

void endDance(bool won) {
  mode = GameMode::DanceEnd;
  char buf[16];
  snprintf(buf, sizeof(buf), "%u%% hype", static_cast<unsigned>(danceEnergy));
  showResult(won ? "What a dance" : "Time's up", buf);
  if (won) {
    g_ui.pet->react(PetReaction::REACT_DANCE, millis() / 1000.0f);
    feedback::chime();
  } else {
    feedback::back();
  }
  Serial.printf("Game: dance energy=%u won=%d\n", danceEnergy, won ? 1 : 0);
}

void startDance() {
  mode = GameMode::DancePlay;
  uiGroupSet(nullptr, 0, false);
  clearStage(sky::Scene::STAGE);
  lv_obj_set_hidden(energyBar, false);
  danceEnergy = 0;
  lv_bar_set_value(energyBar, 0, LV_ANIM_OFF);
  deadline = millis() + DANCE_ROUND_MS;
  lastDecay = millis();
  lastDanceMove = 0;
  setClock(titleLabel, "%lus left");
  uiSceneHintText(gamesScr, DANCE_HINT, LEAVE_HINT);
}

void danceStep() {
  if (mode != GameMode::DancePlay) return;
  danceEnergy = danceEnergy > 92 ? 100 : danceEnergy + 8;
  lv_bar_set_value(energyBar, danceEnergy, LV_ANIM_OFF);
  uint32_t now = millis();
  if (!lastDanceMove || now - lastDanceMove > 1200) {   // one move at a time
    lastDanceMove = now;
    g_ui.pet->react(PetReaction::REACT_DANCE, now / 1000.0f);
  }
  if (danceEnergy >= 100) endDance(true);
}

// --- loop ----------------------------------------------------------------------------

void startSelectedGame() {
  feedback::confirm();
  if (friendList) { uiScreenVersusShow(lobbySelected); return; }
  if (lobbySelected == GAME_ORBIT) startOrbit();
  else if (lobbySelected == GAME_CATCH) startCatch();
  else if (lobbySelected == GAME_REACTION) startReaction();
  else if (lobbySelected == GAME_DANCE) startDance();
  else {
    friendList = true;
    lobbySelected = 0;
    showLobby();
  }
}

void catchItem() {
  if (treatKind == Treat::Rock) {
    catchMisses++;
    feedback::back();
  } else {
    catchScore += treatKind == Treat::Gold ? 3 : 1;
    if (treatKind == Treat::Gold) feedback::confirm();
    else feedback::click();
  }
  catchScoreboard();
  uiNudge(catcher, -7);
}

void gameTick(lv_timer_t*) {
  if (!gamesScr || lv_screen_active() != gamesScr) return;
  uint32_t now = millis();

  if (mode == GameMode::OrbitPlay) {
    orbitTick(now);
  } else if (mode == GameMode::CatchPlay) {
    if (now >= deadline) { endCatch(); return; }
    setClock(clockLabel, "%lus");
    const int fall = 2 + catchScore / 4;
    treatY += fall < TREAT_SPEED_MAX ? fall : TREAT_SPEED_MAX;
    placeTreat();
    if (treatY + TREAT_HALF >= CATCH_Y) {
      const bool caught = abs(treatX - catcherX) <= CATCH_REACH;
      const bool landed = treatY + TREAT_HALF > CATCH_GROUND;
      if (!caught && !landed) return;
      const uint8_t before = catchMisses;
      if (caught) {
        catchItem();
      } else if (treatKind == Treat::Cookie) {   // missing gold or a rock costs nothing
        catchMisses++;
        catchScoreboard();
      }
      if (catchMisses >= 3) { endCatch(); return; }
      if (catchMisses != before) uiNudge(hearts[3 - catchMisses], 4);
      spawnTreat();
    }
  } else if (mode == GameMode::ReactionWait) {
    if (now >= deadline) {
      mode = GameMode::ReactionGo;
      goAt = now;
      lv_obj_set_hidden(petCanvas, true);   // nothing to redraw behind the bubble
      lv_obj_set_hidden(goBubble, false);
      lv_label_set_text(resultLabel, GO_TEXT);
      feedback::chime();
    }
  } else if (mode == GameMode::ReactionGo) {
    if (now - goAt > 1500) endReaction(-1);
  } else if (mode == GameMode::DancePlay) {
    if (now >= deadline) { endDance(false); return; }
    if (now - lastDecay >= 180) {
      lastDecay = now;
      if (danceEnergy > 0) danceEnergy--;
      lv_bar_set_value(energyBar, danceEnergy, LV_ANIM_OFF);
    }
    setClock(titleLabel, "%lus left");
  }
}

lv_obj_t* buildGamesScreen() {
  gamesScr = lv_obj_create(nullptr);
  uiScene(gamesScr, sky::Scene::LIST);
  petCanvas = uiScenePet(gamesScr);

  titleLabel = uiLabel(gamesScr, &dm_sans_16, UI_COL_TEXT);
  aboutLabel = uiLabelBox(gamesScr, &dm_sans_12, UI_COL_MUTED, 160);
  lv_obj_align(aboutLabel, LV_ALIGN_TOP_MID, 0, 32);

  lobbyList = uiBubbleList(gamesScr, ROW_W + 8, 3 * ROW_H + 2 * ROW_GAP, ROW_GAP);   // 3 in view
  lv_obj_align(lobbyList, LV_ALIGN_TOP_MID, 0, 51);
  for (uint8_t i = 0; i < GAME_COUNT; i++) {
    lobbyRow[i] = uiBubble(lobbyList, ROW_W, ROW_H);
    lv_obj_set_user_data(lobbyRow[i], reinterpret_cast<void*>(static_cast<intptr_t>(i)));
    lv_obj_add_event_cb(lobbyRow[i], lobbyFocused, LV_EVENT_FOCUSED, nullptr);
    lv_obj_add_event_cb(lobbyRow[i], lobbyDefocused, LV_EVENT_DEFOCUSED, nullptr);
    lobbyIcon[i] = uiIcon(lobbyRow[i], GAMES[i].icon);
    lv_obj_align(lobbyIcon[i], LV_ALIGN_LEFT_MID, 24, 0);
    lobbyName[i] = uiLabel(lobbyRow[i], &dm_sans_16, UI_COL_TEXT);
    lv_label_set_text(lobbyName[i], GAMES[i].name);
    lv_obj_align(lobbyName[i], LV_ALIGN_LEFT_MID, 60, 0);
  }

  for (uint8_t i = 0; i < 3; i++) {
    hearts[i] = uiIcon(gamesScr, &icon_heart);
    lv_obj_set_pos(hearts[i], 76 + i * 19, 34);
  }
  clockLabel = uiLabel(gamesScr, &dm_sans_14, UI_COL_TEXT);
  lv_obj_set_pos(clockLabel, 139, 33);

  treat = uiIcon(gamesScr, &icon_feed);
  lv_image_set_antialias(treat, false);
  rock = uiIcon(gamesScr, &icon_rock);
  catcher = uiBuddy(gamesScr, CATCHER);

  orbitLayer = uiArena(gamesScr, drawOrbit);
  orbitScore = uiLabel(gamesScr, &dm_sans_44, UI_COL_MUTED);
  lv_obj_align(orbitScore, LV_ALIGN_TOP_MID, 0, 92);
  lv_obj_set_style_text_opa(orbitScore, LV_OPA_60, 0);
#ifdef FINAGOTCHI_PCB_V1
  orbitHelp = uiLabel(gamesScr, &dm_sans_14, UI_COL_TEXT);
  lv_label_set_text(orbitHelp, "Turn, or push to jump");
#else
  orbitHelp = uiLabel(gamesScr, &dm_sans_14, UI_COL_TEXT);
  lv_label_set_text(orbitHelp, "Press to move");
#endif
  lv_obj_align(orbitHelp, LV_ALIGN_TOP_MID, 0, 62);    // above the ball's way down

  goBubble = uiBox(gamesScr, 124, 124);
  lv_obj_align(goBubble, LV_ALIGN_TOP_MID, 0, 46);
  lv_obj_set_style_radius(goBubble, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(goBubble, UI_COL_REWARD, 0);
  lv_obj_set_style_bg_opa(goBubble, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(goBubble, 5, 0);
  lv_obj_set_style_border_color(goBubble, UI_COL_CLOUD, 0);
  lv_obj_t* go = uiLabel(goBubble, &dm_sans_44, UI_COL_ON_REWARD);
  lv_label_set_text(go, "GO!");
  lv_obj_center(go);

  resultLabel = uiLabel(gamesScr, &dm_sans_20, UI_COL_INK);
  lv_obj_align(resultLabel, LV_ALIGN_TOP_MID, 0, 180);

  energyBar = lv_bar_create(gamesScr);
  lv_obj_set_size(energyBar, 156, 18);
  lv_obj_align(energyBar, LV_ALIGN_TOP_MID, 0, 184);
  lv_bar_set_range(energyBar, 0, 100);
  lv_obj_set_style_bg_color(energyBar, lv_color_hex(0xCFE2F5), 0);
  lv_obj_set_style_bg_opa(energyBar, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(energyBar, UI_COL_REWARD, LV_PART_INDICATOR);
  lv_obj_set_style_radius(energyBar, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_radius(energyBar, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);

  uiSceneHint(gamesScr, "play");
  gameTimer = lv_timer_create(gameTick, 40, nullptr);
  return gamesScr;
}

} // namespace

void uiScreenGamesShow() {
  Serial.println("Games: open requested");
  bool freeMenu = g_ui.menuScreen && lv_screen_active() == g_ui.menuScreen;
  if (freeMenu) uiScreenMenuShrink();
  Serial.printf("Games: menu shrunk, heap=%u block=%u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  if (!gamesScr) g_ui.gamesScreen = buildGamesScreen();
  Serial.printf("Games: widgets built, heap=%u block=%u\n", ESP.getFreeHeap(), ESP.getMaxAllocHeap());
  friendList = false;
  lobbySelected = 0;
  showLobby();
  Serial.println("Games: lobby ready");
  lv_screen_load_anim(gamesScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, freeMenu);
  if (freeMenu) uiScreenMenuFreed();
  Serial.println("Games: transition queued");
}

void uiScreenGamesFreed() {
  if (gameTimer) { lv_timer_delete(gameTimer); gameTimer = nullptr; }
  for (uint8_t i = 0; i < GAME_COUNT; i++)
    lobbyRow[i] = lobbyIcon[i] = lobbyName[i] = hearts[i] = nullptr;
  gamesScr = titleLabel = aboutLabel = lobbyList = petCanvas = resultLabel = nullptr;
  goBubble = catcher = treat = clockLabel = energyBar = nullptr;
  rock = orbitLayer = orbitScore = orbitHelp = nullptr;
  g_ui.gamesScreen = nullptr;
}

// Back from a two-player game, onto the list it was picked from.
void uiScreenGamesShowFriends(uint8_t focus) {
  if (!gamesScr) g_ui.gamesScreen = buildGamesScreen();
  friendList = true;
  lobbySelected = focus;
  showLobby();
  const bool fromVersus = uiScreenVersusActive();
  lv_screen_load_anim(gamesScr, LV_SCR_LOAD_ANIM_MOVE_LEFT, 160, 0, fromVersus);
  if (fromVersus) uiScreenVersusFreed();
}

bool uiScreenGamesActive() {
  return gamesScr && lv_screen_active() == gamesScr;
}

// Paddles and catching want every detent, not every second one.
bool uiGamesFineCrown() {
  return uiScreenGamesActive() && (mode == GameMode::OrbitPlay || mode == GameMode::CatchPlay);
}

bool uiGamesQuietCrown() {
  return uiScreenGamesActive() && mode == GameMode::OrbitPlay;
}

void uiScreenGamesNext() {
  if (mode == GameMode::Lobby) {
    lobbySelected = (lobbySelected + 1) % listCount();
    lv_group_focus_obj(lobbyRow[lobbySelected]);
    uiSceneHintAction(gamesScr, friendList || lobbySelected != GAME_FRIEND ? "play" : "choose");
  } else if (mode == GameMode::OrbitPlay) {
    orbitPaddle(1);
  } else if (mode == GameMode::CatchPlay) {
    moveCatcher(1);
  } else {
    danceStep();
  }
}

void uiScreenGamesPrev() {
  if (mode == GameMode::Lobby) {
    lobbySelected = (lobbySelected + listCount() - 1) % listCount();
    lv_group_focus_obj(lobbyRow[lobbySelected]);
    uiSceneHintAction(gamesScr, friendList || lobbySelected != GAME_FRIEND ? "play" : "choose");
  } else if (mode == GameMode::OrbitPlay) {
    orbitPaddle(-1);
  } else if (mode == GameMode::CatchPlay) {
    moveCatcher(-1);
  } else {
    danceStep();
  }
}

void uiScreenGamesActivate() {
  switch (mode) {
    case GameMode::Lobby:       startSelectedGame(); break;
    case GameMode::OrbitPlay:   orbitPaddle(0); break;
    case GameMode::OrbitEnd:    if (millis() - endedAt >= RESULT_HOLD_MS) startOrbit(); break;
    case GameMode::CatchPlay:
      for (int i = 0; i < DASH_STEPS; i++) moveCatcher(lastMove);      // dash
      break;
    case GameMode::CatchEnd:    if (millis() - endedAt >= RESULT_HOLD_MS) startCatch(); break;
    case GameMode::ReactionWait: endReaction(-2); break;
    case GameMode::ReactionGo:   endReaction(static_cast<int32_t>(millis() - goAt)); break;
    case GameMode::ReactionEnd:  startReaction(); break;
    case GameMode::DanceEnd:     startDance(); break;
    default: break;
  }
}

void uiScreenGamesBack() {
  if (!gamesScr) return;
  if (mode != GameMode::Lobby) {
    showLobby();
  } else if (friendList) {
    friendList = false;
    lobbySelected = GAME_FRIEND;
    showLobby();
  } else {
    uiScreenMenuShow();
  }
}
