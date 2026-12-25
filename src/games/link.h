/*
  link.h — two devices playing each other over BLE advertisements.

  There is no connection and no message that can get lost for good: each device
  keeps broadcasting its whole current state, and the other reads it whenever a
  scan catches it. A dropped packet costs a moment, never the game.

  Plain C++ with no Arduino or LVGL, so it is tested on a computer
  (test/vs_games_test.cpp). The radio lives in nearby.cpp.
*/

#pragma once

#include <stddef.h>
#include <stdint.h>

namespace vs {

enum class Game : uint8_t { RALLY = 0, DUEL = 1, SPIN = 2 };
constexpr uint8_t GAME_COUNT = 3;

constexpr size_t PACKET_SIZE = 24;       // manufacturer data, fits a scan response
constexpr uint16_t NONE = 0xFFFF;        // no result yet
constexpr uint16_t FOUL = 0xFFFE;        // false start, or too slow
constexpr uint32_t JOIN_TIMEOUT_MS = 4000;
constexpr uint32_t LOST_TIMEOUT_MS = 8000;
constexpr uint8_t RALLY_LOSE_AT = 3;     // misses that end a rally game

struct Packet {
  uint32_t from = 0;             // 24-bit device id
  uint32_t to = 0;               // 0 = looking for anyone
  Game game = Game::RALLY;
  uint8_t match = 0;             // picked by the host
  uint8_t round = 1;
  uint16_t result = NONE;        // mine for `round`, lower wins
  uint16_t lastResult = NONE;    // mine for `round - 1`
  uint8_t progress = 0;          // spin race, live, 0..100
  uint8_t misses = 0;            // rally: balls I let through
  uint8_t sent = 0;              // rally: balls I have passed over
  uint8_t aim = 0;               // rally: where the last one is heading
  uint8_t stage = 0;             // my pet, drawn on the other screen
  bool bye = false;              // leaving
};

void encode(const Packet& p, uint8_t out[PACKET_SIZE]);
bool decode(const uint8_t* data, size_t len, Packet& out);

enum class Phase : uint8_t { OFF, SEEKING, JOINING, PAIRED, LOST };

class Link {
 public:
  void start(uint32_t id, Game game, uint8_t nonce, uint8_t stage, uint32_t now);
  void stop();                                   // the next out() says goodbye
  void receive(const Packet& p, uint32_t now);
  void update(uint32_t now);

  const Packet& out() const { return mine_; }
  const Packet& peer() const { return theirs_; }
  Phase phase() const { return phase_; }
  bool host() const { return host_; }

  // Turn-by-turn games: a round starts once both are on it.
  bool bothReady() const;
  void submit(uint16_t result) { mine_.result = result; }
  uint16_t theirResult() const;                  // for my round, or NONE
  void setProgress(uint8_t percent) { mine_.progress = percent; }
  uint8_t theirProgress() const;
  void nextRound();

  // Rally: exactly one side holds the ball.
  bool holdsBall() const { return ball_; }
  void pass(uint8_t aim);
  bool takeBall(uint8_t& aim);                   // true once per ball sent to me
  void miss();                                   // I serve again
  uint8_t myMisses() const { return mine_.misses; }
  uint8_t theirMisses() const;

 private:
  void pair(const Packet& p, uint32_t now);
  void hear(const Packet& p, uint32_t now);

  Packet mine_;
  Packet theirs_;
  Phase phase_ = Phase::OFF;
  uint32_t lastHeard_ = 0;
  uint32_t joinAt_ = 0;
  uint8_t nonce_ = 0;
  uint8_t taken_ = 0;            // their `sent` I have already received
  uint8_t theirMisses_ = 0;
  bool host_ = false;
  bool ball_ = false;
};

}  // namespace vs
