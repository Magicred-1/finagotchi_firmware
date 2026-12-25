#include "arena.h"

#include <math.h>

namespace arena {

namespace {
constexpr float RAD = 0.017453292519943295f;
constexpr float SPEED_START = 68.0f;
constexpr float SPEED_STEP = 4.0f;
constexpr float SPEED_MAX = 175.0f;

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
float wrap360(float a) {
  a = fmodf(a, 360.0f);
  return a < 0 ? a + 360.0f : a;
}
}  // namespace

float angleDiff(float a, float b) {
  float d = fmodf(a - b, 360.0f);
  if (d > 180.0f) d -= 360.0f;
  if (d < -180.0f) d += 360.0f;
  return d;
}

void Orbit::start(uint32_t seed) {
  x = 0;
  y = -20;
  paddle = 90.0f;
  score = 0;
  over = false;
  const float heading = (90.0f + static_cast<float>(static_cast<int>(seed % 51) - 25)) * RAD;
  vx = cosf(heading) * SPEED_START;
  vy = sinf(heading) * SPEED_START;
}

void Orbit::turn(int direction) {
  paddle = wrap360(paddle + direction * ORBIT_STEP);
}

void Orbit::flip() {
  paddle = wrap360(paddle + 180.0f);
}

bool Orbit::step(float seconds) {
  if (over) return false;
  x += vx * seconds;
  y += vy * seconds;
  const float r = sqrtf(x * x + y * y);
  if (r < RIM - BALL_R || x * vx + y * vy <= 0) return false;

  const float hit = atan2f(y, x) / RAD;
  const float off = angleDiff(hit, paddle);
  if (fabsf(off) > ORBIT_HALF + 5.0f) {
    if (r > RIM + 6.0f) over = true;       // until then the paddle can still save it
    return false;
  }

  // Back across the middle, pushed towards the side of the paddle it hit.
  float speed = sqrtf(vx * vx + vy * vy) + SPEED_STEP;
  if (speed > SPEED_MAX) speed = SPEED_MAX;
  const float nx = x / r, ny = y / r;
  const float dot = vx * nx + vy * ny;
  const float rx = vx - 2 * dot * nx, ry = vy - 2 * dot * ny;
  float turnBy = angleDiff(atan2f(ry, rx) / RAD, hit + 180.0f) + off * 0.9f;
  turnBy = clampf(turnBy, -55.0f, 55.0f);  // never skims along the rim
  const float out = (hit + 180.0f + turnBy) * RAD;
  vx = cosf(out) * speed;
  vy = sinf(out) * speed;
  x = nx * (RIM - BALL_R);
  y = ny * (RIM - BALL_R);
  score++;
  return true;
}

float rallyAngle(uint8_t aim) {
  return 40.0f + aim * 100.0f / 255.0f;
}

uint8_t rallyAim(float angle) {
  return static_cast<uint8_t>(lroundf((clampf(angle, 40.0f, 140.0f) - 40.0f) * 255.0f / 100.0f));
}

bool rallyCaught(float target, float paddle) {
  return fabsf(angleDiff(target, paddle)) <= RALLY_HALF + 4.0f;
}

uint8_t rallyReturn(float target, float paddle, int jitter) {
  const float off = clampf(angleDiff(target, paddle) / RALLY_HALF, -1.0f, 1.0f);
  return rallyAim(90.0f + off * 45.0f + jitter);
}

uint32_t rallyFlightMs(uint16_t passes) {
  const uint32_t faster = passes * 110u;
  return faster >= 1000u ? 900u : 1900u - faster;
}

}  // namespace arena
