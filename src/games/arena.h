/*
  arena.h — the ball games on the round screen: Orbit (solo) and Rally (two
  devices). Angles are screen angles: 0 = right, clockwise, 90 = bottom.
  Positions are pixels from the screen centre. No Arduino or LVGL.
*/

#pragma once

#include <stdint.h>

namespace arena {

constexpr float RIM = 104.0f;             // where the ball meets a paddle
constexpr float BALL_R = 8.0f;
constexpr float ORBIT_HALF = 24.0f;       // half a paddle, degrees
constexpr float ORBIT_STEP = 14.0f;       // per crown detent
constexpr float RALLY_HALF = 17.0f;
constexpr float RALLY_STEP = 10.0f;
constexpr float RALLY_MIN = 30.0f;        // the paddle stays on the lower arc
constexpr float RALLY_MAX = 150.0f;

float angleDiff(float a, float b);        // a - b, in -180..180

struct Orbit {
  float x = 0, y = 0, vx = 0, vy = 0;     // px, px/s
  float paddle = 90.0f;
  uint16_t score = 0;
  bool over = false;

  void start(uint32_t seed);
  void turn(int direction);
  void flip();                            // crown push: jump across
  bool step(float seconds);               // true when it bounced
};

// A ball crosses the air gap as one byte: the angle it will reach.
float rallyAngle(uint8_t aim);
uint8_t rallyAim(float angle);
bool rallyCaught(float target, float paddle);
uint8_t rallyReturn(float target, float paddle, int jitter);   // off-centre sends it wide
uint32_t rallyFlightMs(uint16_t passes);  // faster as the rally goes on

}  // namespace arena
