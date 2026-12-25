// Two devices over a bad radio, and the ball physics.
//   c++ -std=gnu++17 -Isrc test/vs_games_test.cpp src/games/link.cpp src/games/arena.cpp -o /tmp/vs && /tmp/vs
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <vector>

#include "games/arena.h"
#include "games/link.h"

using namespace vs;

static int fails = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)

static uint32_t rng = 1;
static int roll(int n) { rng = rng * 1664525u + 1013904223u; return static_cast<int>((rng >> 8) % n); }

// Each device broadcasts every 30 ms; packets are lost or arrive late, out of order.
struct Air {
  struct Flight { uint32_t at; int to; uint8_t data[PACKET_SIZE]; };
  std::vector<Link*> links;
  std::deque<Flight> flights;
  uint32_t now = 1000;
  int loss = 0;
  void step() {
    now += 30;
    for (size_t i = 0; i < links.size(); i++) {
      if (!links[i]) continue;
      for (size_t j = 0; j < links.size(); j++) {
        if (i == j || roll(100) < loss) continue;
        Flight f;
        f.at = now + 20 + roll(150);
        f.to = static_cast<int>(j);
        encode(links[i]->out(), f.data);
        flights.push_back(f);
      }
    }
    for (size_t k = 0; k < flights.size();) {
      if (flights[k].at > now) { k++; continue; }
      Packet p;
      if (links[flights[k].to] && decode(flights[k].data, PACKET_SIZE, p)) links[flights[k].to]->receive(p, now);
      flights.erase(flights.begin() + k);
    }
    for (Link* l : links) if (l) l->update(now);
  }
  bool until(uint32_t ms, bool (*done)(Air&)) {
    for (uint32_t end = now + ms; now < end;) { step(); if (done(*this)) return true; }
    return false;
  }
};

static bool paired(Air& a) {
  return a.links[0]->phase() == Phase::PAIRED && a.links[1]->phase() == Phase::PAIRED;
}

static void packets() {
  Packet p, q;
  p.from = 0xABCDEF; p.to = 0x010203; p.game = Game::SPIN; p.match = 7; p.round = 9;
  p.result = 1234; p.lastResult = FOUL; p.progress = 55; p.misses = 2; p.sent = 200; p.aim = 130; p.stage = 3; p.bye = true;
  uint8_t d[PACKET_SIZE];
  encode(p, d);
  CHECK(decode(d, PACKET_SIZE, q));
  CHECK(q.from == p.from && q.to == p.to && q.game == p.game && q.match == 7 && q.round == 9);
  CHECK(q.result == 1234 && q.lastResult == FOUL && q.progress == 55 && q.misses == 2);
  CHECK(q.sent == 200 && q.aim == 130 && q.stage == 3 && q.bye);
  CHECK(PACKET_SIZE + 2 <= 31);                       // one scan response
  d[4] = 1; CHECK(!decode(d, PACKET_SIZE, q));        // nearby presence is version 1
  CHECK(!decode(d, 13, q));
}

static void pairing(int loss) {
  Link a, b;
  Air air; air.loss = loss; air.links = {&a, &b};
  a.start(0x200000, Game::DUEL, 11, 1, air.now);
  b.start(0x100000, Game::DUEL, 22, 2, air.now);
  CHECK(air.until(30000, paired));
  CHECK(a.host() != b.host());
  CHECK(b.host());                                    // lower id
  CHECK(a.out().match == b.out().match);
  CHECK(a.peer().stage == 2 && b.peer().stage == 1);

  Link c; air.links.push_back(&c);                    // a third device looking
  c.start(0x050000, Game::DUEL, 33, 0, air.now);
  for (int i = 0; i < 600; i++) air.step();
  CHECK(a.phase() == Phase::PAIRED && b.phase() == Phase::PAIRED);
  CHECK(c.phase() != Phase::PAIRED);
  CHECK(a.out().to == 0x100000 && b.out().to == 0x200000);
}

static void differentGames() {
  Link a, b;
  Air air; air.links = {&a, &b};
  a.start(1, Game::DUEL, 1, 0, air.now);
  b.start(2, Game::SPIN, 2, 0, air.now);
  CHECK(!air.until(5000, paired));
}

static void rounds(int loss) {
  Link a, b;
  Air air; air.loss = loss; air.links = {&a, &b};
  a.start(1, Game::DUEL, 5, 0, air.now);
  b.start(2, Game::DUEL, 6, 0, air.now);
  CHECK(air.until(30000, paired));
  int played = 0;
  for (int r = 0; r < 25; r++) {
    Link* l[2] = {&a, &b};
    uint16_t mine[2] = { static_cast<uint16_t>(roll(10) ? 200 + roll(400) : FOUL),
                         static_cast<uint16_t>(roll(10) ? 200 + roll(400) : FOUL) };
    int delay[2] = { roll(60), roll(60) }, again[2] = { roll(40), roll(40) };
    uint16_t seen[2] = { NONE, NONE };
    bool sent[2] = { false, false }, moved[2] = { false, false };
    for (int t = 0; t < 2000 && !(moved[0] && moved[1]); t++) {
      air.step();
      for (int i = 0; i < 2; i++) {
        if (moved[i] || !l[i]->bothReady()) continue;
        if (!sent[i]) { if (delay[i]-- <= 0) { l[i]->submit(mine[i]); sent[i] = true; } continue; }
        if (seen[i] == NONE) seen[i] = l[i]->theirResult();
        if (seen[i] != NONE && again[i]-- <= 0) { l[i]->nextRound(); moved[i] = true; }
      }
    }
    CHECK(moved[0] && moved[1]);
    CHECK(seen[0] == mine[1] && seen[1] == mine[0]);  // both judge the same two numbers
    if (!(moved[0] && moved[1])) break;
    played++;
  }
  CHECK(played == 25);
}

static void rally(int loss) {
  Link a, b;
  Air air; air.loss = loss; air.links = {&a, &b};
  a.start(1, Game::RALLY, 5, 0, air.now);
  b.start(2, Game::RALLY, 6, 0, air.now);
  CHECK(air.until(30000, paired));
  Link* l[2] = {&a, &b};
  for (int game = 0; game < 6; game++) {
    int passed[2] = {0, 0}, got[2] = {0, 0}, wait[2] = {5, 5};
    uint8_t lastAim[2] = {0, 0};
    for (int t = 0; t < 8000; t++) {
      air.step();
      CHECK(!(a.holdsBall() && b.holdsBall()));       // never two balls
      if (a.myMisses() >= 3 || b.myMisses() >= 3) break;
      for (int i = 0; i < 2; i++) {
        uint8_t aim;
        if (!l[i]->bothReady()) continue;
        if (l[i]->takeBall(aim)) { got[i]++; CHECK(aim == lastAim[1 - i]); wait[i] = 3 + roll(10); }
        if (l[i]->holdsBall() && wait[i]-- <= 0) {
          if (got[i] && roll(5) == 0) { l[i]->miss(); wait[i] = 8; }
          if (l[i]->myMisses() < 3) { lastAim[i] = static_cast<uint8_t>(roll(256)); l[i]->pass(lastAim[i]); passed[i]++; }
        }
      }
    }
    CHECK(a.myMisses() >= 3 || b.myMisses() >= 3);
    for (int t = 0; t < 300; t++) air.step();
    CHECK(a.theirMisses() == b.myMisses() && b.theirMisses() == a.myMisses());
    for (int i = 0; i < 2; i++) CHECK(passed[i] - got[1 - i] >= 0 && passed[i] - got[1 - i] <= 1);
    const bool bWon = a.myMisses() >= 3;
    a.nextRound();
    for (int t = 0; t < 100; t++) air.step();
    if (bWon) CHECK(b.theirMisses() == 3);             // a moving on doesn't erase the win
    b.nextRound();
    for (int t = 0; t < 100; t++) air.step();
    CHECK(a.theirMisses() == 0 && b.theirMisses() == 0);
    CHECK(a.holdsBall() != b.holdsBall());             // the host serves again
  }
}

// The loser starts a rematch before the winner has heard about the last miss.
static void quickRematch() {
  Link a, b;
  Air air; air.links = {&a, &b};
  a.start(1, Game::RALLY, 5, 0, air.now);
  b.start(2, Game::RALLY, 6, 0, air.now);
  CHECK(air.until(5000, paired));
  air.loss = 100;
  b.miss(); b.miss(); b.miss();
  b.nextRound();
  air.loss = 0;
  for (int i = 0; i < 40; i++) air.step();
  CHECK(a.theirMisses() == 3 && a.myMisses() == 0);
}

static void leaving() {
  Link a, b;
  Air air; air.links = {&a, &b};
  a.start(1, Game::SPIN, 5, 0, air.now);
  b.start(2, Game::SPIN, 6, 0, air.now);
  CHECK(air.until(5000, paired));
  b.stop();                                           // says goodbye
  for (int i = 0; i < 20; i++) air.step();
  CHECK(a.phase() == Phase::LOST);

  a.start(1, Game::SPIN, 7, 0, air.now);
  b.start(2, Game::SPIN, 8, 0, air.now);
  CHECK(air.until(5000, paired));
  air.links[1] = nullptr;                             // switched off
  for (int i = 0; i < 100; i++) air.step();
  CHECK(a.phase() == Phase::PAIRED);
  for (int i = 0; i < 250; i++) air.step();
  CHECK(a.phase() == Phase::LOST);
}

static void orbit() {
  using namespace arena;
  int best = 0, total = 0;
  for (uint32_t seed = 0; seed < 200; seed++) {
    Orbit o; o.start(seed);
    float worst = 0;
    for (int t = 0; t < 6000 && !o.over && o.score < 60; t++) {
      // A player who turns towards where the ball is heading, a few detents a second.
      const float ball = atan2f(o.y + o.vy * 0.35f, o.x + o.vx * 0.35f) * 57.29578f;
      const float off = angleDiff(ball, o.paddle);
      if (t % 2 == 0 && fabsf(off) > 8) { if (fabsf(off) > 130) o.flip(); else o.turn(off > 0 ? 1 : -1); }
      o.step(0.033f);
      worst = fmaxf(worst, sqrtf(o.x * o.x + o.y * o.y));
    }
    CHECK(worst <= RIM + 16);
    total += o.score;
    if (o.score > best) best = o.score;
  }
  printf("orbit: average %d bounces, best %d\n", total / 200, best);
  CHECK(total / 200 >= 15);

  Orbit idle; idle.start(3); idle.paddle = 270;       // paddle out of the way
  int t = 0;
  while (!idle.over && t < 600) { idle.step(0.033f); t++; }
  CHECK(idle.over && idle.score == 0);
}

static void rallyMaths() {
  using namespace arena;
  for (int aim = 0; aim < 256; aim++) {
    const float a = rallyAngle(static_cast<uint8_t>(aim));
    CHECK(a >= RALLY_MIN && a <= RALLY_MAX);          // always reachable
    CHECK(abs(rallyAim(a) - aim) <= 1);
  }
  CHECK(rallyCaught(90, 90) && rallyCaught(90, 70) && !rallyCaught(90, 50));
  CHECK(rallyAngle(rallyReturn(90, 90, 0)) > 89 && rallyAngle(rallyReturn(90, 90, 0)) < 91);
  CHECK(rallyAngle(rallyReturn(110, 90, 0)) > 120);
  CHECK(rallyFlightMs(0) == 1900 && rallyFlightMs(100) == 900 && rallyFlightMs(5) > rallyFlightMs(6));
}

int main() {
  packets();
  rallyMaths();
  orbit();
  differentGames();
  leaving();
  quickRematch();
  for (int loss : {0, 40, 80}) {
    for (uint32_t s = 1; s <= 5; s++) { rng = s * 977; pairing(loss); rounds(loss); rally(loss); }
    printf("loss %d%%: done\n", loss);
  }
  printf(fails ? "%d FAILURES\n" : "all passed\n", fails);
  return fails != 0;
}
