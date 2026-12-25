#include "link.h"

namespace vs {

namespace {
void put24(uint8_t* p, uint32_t v) { p[0] = v >> 16; p[1] = v >> 8; p[2] = v; }
uint32_t get24(const uint8_t* p) { return (uint32_t(p[0]) << 16) | (uint32_t(p[1]) << 8) | p[2]; }
void put16(uint8_t* p, uint16_t v) { p[0] = v >> 8; p[1] = v; }
uint16_t get16(const uint8_t* p) { return uint16_t((p[0] << 8) | p[1]); }
}  // namespace

// 0xFFFF company id, "FG", version 2. Nearby presence is "FG" version 1, so
// older firmware ignores these.
void encode(const Packet& p, uint8_t out[PACKET_SIZE]) {
  out[0] = 0xFF; out[1] = 0xFF; out[2] = 'F'; out[3] = 'G'; out[4] = 2;
  put24(out + 5, p.from);
  put24(out + 8, p.to);
  out[11] = static_cast<uint8_t>(p.game);
  out[12] = p.match;
  out[13] = p.round;
  put16(out + 14, p.result);
  put16(out + 16, p.lastResult);
  out[18] = p.progress;
  out[19] = p.misses;
  out[20] = p.sent;
  out[21] = p.aim;
  out[22] = p.stage;
  out[23] = p.bye ? 1 : 0;
}

bool decode(const uint8_t* d, size_t len, Packet& p) {
  if (len != PACKET_SIZE || d[0] != 0xFF || d[1] != 0xFF || d[2] != 'F' || d[3] != 'G' || d[4] != 2)
    return false;
  if (d[11] >= GAME_COUNT) return false;
  p.from = get24(d + 5);
  p.to = get24(d + 8);
  p.game = static_cast<Game>(d[11]);
  p.match = d[12];
  p.round = d[13];
  p.result = get16(d + 14);
  p.lastResult = get16(d + 16);
  p.progress = d[18];
  p.misses = d[19];
  p.sent = d[20];
  p.aim = d[21];
  p.stage = d[22];
  p.bye = d[23] & 1;
  return p.from != 0;
}

void Link::start(uint32_t id, Game game, uint8_t nonce, uint8_t stage, uint32_t now) {
  mine_ = Packet();
  theirs_ = Packet();
  mine_.from = id & 0xFFFFFF;
  mine_.game = game;
  mine_.stage = stage;
  nonce_ = nonce;
  phase_ = Phase::SEEKING;
  lastHeard_ = now;
  taken_ = theirMisses_ = 0;
  host_ = ball_ = false;
}

void Link::stop() {
  mine_.bye = true;
  phase_ = Phase::OFF;
}

void Link::pair(const Packet& p, uint32_t now) {
  phase_ = Phase::PAIRED;
  ball_ = host_;                 // the host serves first
  theirs_ = p;
  hear(p, now);
}

// Packets can arrive late and out of order, so what I know of them only ever
// moves forward: a newer round replaces everything, and within a round results
// stick and counters only grow.
void Link::hear(const Packet& p, uint32_t now) {
  lastHeard_ = now;
  const int8_t newer = static_cast<int8_t>(p.round - theirs_.round);
  if (newer > 0) {
    theirs_ = p;
  } else if (newer == 0) {
    if (p.result != NONE) theirs_.result = p.result;
    if (p.lastResult != NONE) theirs_.lastResult = p.lastResult;
    if (p.progress > theirs_.progress) theirs_.progress = p.progress;
    if (p.misses > theirs_.misses) theirs_.misses = p.misses;
    if (static_cast<int8_t>(p.sent - theirs_.sent) > 0) {
      theirs_.sent = p.sent;
      theirs_.aim = p.aim;
    }
    theirs_.stage = p.stage;
  }
  if (theirs_.round == mine_.round) theirMisses_ = theirs_.misses;
}

// A player only moves to the next rally game once this one is over. If they
// have, and I did not lose it, they did.
uint8_t Link::theirMisses() const {
  if (theirs_.round == static_cast<uint8_t>(mine_.round + 1) && mine_.misses < RALLY_LOSE_AT)
    return RALLY_LOSE_AT;
  return theirMisses_;
}

void Link::receive(const Packet& p, uint32_t now) {
  if (phase_ == Phase::OFF || phase_ == Phase::LOST) return;
  if (p.from == mine_.from || p.game != mine_.game) return;

  if (phase_ == Phase::SEEKING) {
    if (p.bye) return;
    if (p.to == mine_.from && p.round == 1) {        // they host, I join
      mine_.to = p.from;
      mine_.match = p.match;
      host_ = false;
      pair(p, now);
    } else if (p.to == 0 && mine_.from < p.from) {   // lower id hosts
      mine_.to = p.from;
      mine_.match = nonce_;
      host_ = true;
      phase_ = Phase::JOINING;
      joinAt_ = now;
    }
    return;
  }

  if (p.from != mine_.to) return;
  const bool toMe = p.to == mine_.from && p.match == mine_.match;
  if (phase_ == Phase::JOINING) {
    if (toMe) pair(p, now);
    return;
  }
  if (!toMe) return;
  if (p.bye) { phase_ = Phase::LOST; return; }
  hear(p, now);
}

void Link::update(uint32_t now) {
  if (phase_ == Phase::JOINING && now - joinAt_ > JOIN_TIMEOUT_MS) {
    phase_ = Phase::SEEKING;
    mine_.to = 0;
    mine_.match = 0;
  } else if (phase_ == Phase::PAIRED && now - lastHeard_ > LOST_TIMEOUT_MS) {
    phase_ = Phase::LOST;
  }
}

bool Link::bothReady() const {
  return phase_ == Phase::PAIRED && theirs_.round >= mine_.round;
}

// They may already be on the next round: their result for mine moved to
// lastResult.
uint16_t Link::theirResult() const {
  if (theirs_.round == mine_.round) return theirs_.result;
  if (theirs_.round == static_cast<uint8_t>(mine_.round + 1)) return theirs_.lastResult;
  return NONE;
}

uint8_t Link::theirProgress() const {
  return theirs_.round == mine_.round ? theirs_.progress : 0;
}

void Link::nextRound() {
  mine_.lastResult = mine_.result;
  mine_.result = NONE;
  mine_.progress = 0;
  mine_.round++;
  mine_.misses = mine_.sent = mine_.aim = 0;
  taken_ = 0;
  theirMisses_ = theirs_.round == mine_.round ? theirs_.misses : 0;
  ball_ = host_;
}

void Link::pass(uint8_t aim) {
  if (!ball_) return;
  ball_ = false;
  mine_.aim = aim;
  mine_.sent++;
}

bool Link::takeBall(uint8_t& aim) {
  if (phase_ != Phase::PAIRED || theirs_.round != mine_.round ||
      static_cast<int8_t>(theirs_.sent - taken_) <= 0) return false;
  taken_ = theirs_.sent;
  ball_ = true;
  aim = theirs_.aim;
  return true;
}

void Link::miss() {
  mine_.misses++;
}

}  // namespace vs
