#include "pet.h"
#include "sky.h"

#include <array>

// ---------------------------------------------------------------------------
// utils/math.ts
// ---------------------------------------------------------------------------

namespace {

inline float clampf(float v, float lo = 0.0f, float hi = 1.0f) {
  return v < lo ? lo : (v > hi ? hi : v);
}
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float easeOutQuint(float t) {
  float u = 1.0f - t;
  return 1.0f - u * u * u * u * u;
}
inline float easeOutCubic(float t) {
  float u = 1.0f - t;
  return 1.0f - u * u * u;
}

float loopNoise(float t, float period, float seed) {
  float p = (t / period) * TWO_PI;
  return 0.55f * sinf(p + seed)
       + 0.30f * sinf(2.0f * p + seed * 1.7f + 1.1f)
       + 0.15f * sinf(3.0f * p + seed * 2.3f + 2.4f);
}

// createRng — mulberry32-style, bit-exact port
uint32_t rngState;
float rngNext() {
  rngState += 0x6D2B79F5u;
  uint32_t t = rngState;
  t = (t ^ (t >> 15)) * (1u | t);
  uint32_t prod = (t ^ (t >> 7)) * (61u | t);
  t = (t + prod) ^ t;
  return static_cast<float>(t ^ (t >> 14)) / 4294967296.0f;
}

// ---------------------------------------------------------------------------
// profiles.ts — exact radial profiles, 64 samples.
// theta = 0 points right, grows clockwise (y-down screen coords).
// GHOST_PROFILES.hem/.curl/.arms are copied verbatim from profiles.ts
// (generated from the ghost IP artwork by tools/radial_convert.py, max radius
// normalized to 0.55). Do not hand-edit; regenerate from the app repo.
// ---------------------------------------------------------------------------

const float GHOST_HEM[FinagotchiPet::NRAD] = {
  0.3912f, 0.3923f, 0.3965f, 0.4039f, 0.4144f, 0.4281f, 0.4451f, 0.4662f,
  0.4900f, 0.5104f, 0.5190f, 0.5092f, 0.4776f, 0.4559f, 0.4468f, 0.4538f,
  0.4466f, 0.4399f, 0.4479f, 0.4681f, 0.4849f, 0.4837f, 0.4959f, 0.5184f,
  0.5477f, 0.5500f, 0.5180f, 0.4687f, 0.4199f, 0.3910f, 0.3763f, 0.3691f,
  0.3670f, 0.3687f, 0.3733f, 0.3809f, 0.3914f, 0.4045f, 0.4186f, 0.4329f,
  0.4464f, 0.4592f, 0.4708f, 0.4816f, 0.4910f, 0.4988f, 0.5047f, 0.5087f,
  0.5113f, 0.5121f, 0.5110f, 0.5079f, 0.5033f, 0.4965f, 0.4881f, 0.4778f,
  0.4666f, 0.4546f, 0.4418f, 0.4283f, 0.4157f, 0.4051f, 0.3978f, 0.3931f,
};

const float GHOST_CURL[FinagotchiPet::NRAD] = {
  0.4336f, 0.4319f, 0.4317f, 0.4331f, 0.4359f, 0.4401f, 0.4447f, 0.4495f,
  0.4544f, 0.4586f, 0.4619f, 0.4640f, 0.4657f, 0.4668f, 0.4680f, 0.4693f,
  0.4718f, 0.4758f, 0.4819f, 0.4899f, 0.4998f, 0.5109f, 0.5231f, 0.5342f,
  0.5439f, 0.5500f, 0.5477f, 0.4891f, 0.4302f, 0.3783f, 0.3819f, 0.3878f,
  0.3947f, 0.4031f, 0.4117f, 0.4203f, 0.4289f, 0.4376f, 0.4460f, 0.4535f,
  0.4609f, 0.4678f, 0.4743f, 0.4798f, 0.4844f, 0.4882f, 0.4914f, 0.4937f,
  0.4956f, 0.4962f, 0.4966f, 0.4962f, 0.4951f, 0.4926f, 0.4895f, 0.4853f,
  0.4800f, 0.4739f, 0.4672f, 0.4605f, 0.4531f, 0.4464f, 0.4407f, 0.4365f,
};

const float GHOST_ARMS[FinagotchiPet::NRAD] = {
  0.4486f, 0.4351f, 0.4082f, 0.3940f, 0.4023f, 0.4486f, 0.5026f, 0.5448f,
  0.5500f, 0.5282f, 0.4971f, 0.4683f, 0.4467f, 0.4310f, 0.4203f, 0.4141f,
  0.4122f, 0.4141f, 0.4203f, 0.4310f, 0.4467f, 0.4663f, 0.4834f, 0.4915f,
  0.4869f, 0.4731f, 0.4541f, 0.4342f, 0.4161f, 0.4045f, 0.4139f, 0.4384f,
  0.4659f, 0.4484f, 0.4240f, 0.4004f, 0.4106f, 0.4213f, 0.4327f, 0.4436f,
  0.4539f, 0.4628f, 0.4705f, 0.4764f, 0.4810f, 0.4836f, 0.4851f, 0.4851f,
  0.4845f, 0.4825f, 0.4797f, 0.4757f, 0.4709f, 0.4642f, 0.4561f, 0.4462f,
  0.4362f, 0.4248f, 0.4128f, 0.3999f, 0.3879f, 0.3772f, 0.3975f, 0.4244f,
};

float gRadii[kPetStateCount][FinagotchiPet::NRAD];
bool  gTablesReady = false;

void buildTables() {
  if (gTablesReady) return;
  gTablesReady = true;

  for (int i = 0; i < FinagotchiPet::NRAD; i++) {
    float theta = static_cast<float>(i) / FinagotchiPet::NRAD * TWO_PI;
    float degrees = static_cast<float>(i) / FinagotchiPet::NRAD * 360.0f;
    float c = fabsf(cosf(theta));
    float s = fabsf(sinf(theta));

    // egg: superellipse, n 2.5 bottom / 1.8 top, wobble sin(3t) — unchanged
    float n = degrees < 180.0f ? 2.5f : 1.8f;
    float se = powf(powf(c, n) + powf(s, n), -1.0f / n);
    gRadii[static_cast<size_t>(PetState::PET_EGG)][i] = clampf(0.45f * se + 0.015f * sinf(3.0f * theta));
  }

  // Ghost silhouettes ride on the coinling/hodler/whale stages (engine.ts).
  memcpy(gRadii[static_cast<size_t>(PetState::PET_COINLING)], GHOST_HEM,  sizeof(GHOST_HEM));
  memcpy(gRadii[static_cast<size_t>(PetState::PET_HODLER)],   GHOST_CURL, sizeof(GHOST_CURL));
  memcpy(gRadii[static_cast<size_t>(PetState::PET_WHALE)],    GHOST_ARMS, sizeof(GHOST_ARMS));
}

} // namespace

// shape.ts radiusAtAngle: linear interpolation between nearest samples.
float FinagotchiPet::radiusAt(const float* radii, float theta) const {
  float t = theta * (static_cast<float>(NRAD) / TWO_PI);
  float tf = floorf(t);
  int i0 = (static_cast<int>(tf) % NRAD + NRAD) % NRAD;
  int i1 = (i0 + 1) % NRAD;
  return lerpf(radii[i0], radii[i1], t - tf);
}

// ---------------------------------------------------------------------------
// face.ts — blink schedule, blinkScale, eyePoses.
// ---------------------------------------------------------------------------

namespace {

float gBlinks[512];
int   gBlinkCount = 0;
const float BLINK_DUR = 0.18f;

void buildBlinks() {
  rngState = 0x5eedu;
  gBlinkCount = 0;
  float t = 1.4f;
  while (t < 900.0f && gBlinkCount < 510) {
    gBlinks[gBlinkCount++] = t;
    t += 1.9f + rngNext() * 2.7f;
    if (rngNext() < 0.18f) {           // occasional double blink
      gBlinks[gBlinkCount++] = t;
      t += 0.24f;
    }
  }
}

float blinkLid(float t) {
  t = fmodf(t, 900.0f);   // wrap: the web schedule ends at 900 s; loop it
  for (int i = 0; i < gBlinkCount; i++) {
    float start = gBlinks[i];
    if (t < start) break;
    float k = (t - start) / BLINK_DUR;
    if (k >= 0.0f && k <= 1.0f) {
      return k < 0.45f ? 1.0f - k / 0.45f : (k - 0.45f) / 0.55f;
    }
  }
  return 1.0f;
}

inline float blinkScale(float lid) { return 0.06f + 0.94f * clampf(lid); }

// Rotate two vectors in their common plane (face.ts spin).
void spin3(const float u[3], const float v[3], float angle,
           float outU[3], float outV[3]) {
  float c = cosf(angle), s = sinf(angle);
  for (int i = 0; i < 3; i++) {
    outU[i] = u[i] * c + v[i] * s;
    outV[i] = v[i] * c - u[i] * s;
  }
}

// face.ts eyePoses. Screen coords: x right, y down, z toward viewer.
// Index 0 = inner eye, index 1 = outer eye.
void eyePoses(float yawDeg, float pitchDeg, float rollDeg,
              float scale, float splitDeg, FinagotchiPet::EyePose out[2]) {
  float fwd[3] = {0, 0, 1}, rgt[3] = {1, 0, 0}, dwn[3] = {0, 1, 0};
  float t1[3], t2[3];

  spin3(fwd, rgt, yawDeg * DEG_TO_RAD, t1, t2);
  memcpy(fwd, t1, sizeof(t1)); memcpy(rgt, t2, sizeof(t2));
  spin3(dwn, fwd, pitchDeg * DEG_TO_RAD, t1, t2);
  memcpy(dwn, t1, sizeof(t1)); memcpy(fwd, t2, sizeof(t2));
  spin3(rgt, dwn, rollDeg * DEG_TO_RAD, t1, t2);
  memcpy(rgt, t1, sizeof(t1)); memcpy(dwn, t2, sizeof(t2));

  for (int i = 0; i < 2; i++) {
    float side = (i == 0) ? -1.0f : 1.0f;
    float ef[3], er[3];
    spin3(fwd, rgt, splitDeg * side * DEG_TO_RAD, ef, er);
    out[i].x = ef[0] * scale;
    out[i].y = ef[1] * scale;
    out[i].a = er[0]; out[i].b = er[1];
    out[i].c = dwn[0]; out[i].d = dwn[1];
    out[i].depth = ef[2];
  }
}

// shape.ts capsulePath sampled: stadium boundary, axis along the longer side.
int capsulePoints(float w, float h, float* xs, float* ys, int maxN) {
  float r = fminf(w, h) * 0.5f;
  float L = fabsf(w - h) * 0.5f;
  bool horizontal = w >= h;
  const int H = 9;   // samples per semicircle
  int n = 0;
  for (int i = 0; i < H && n < maxN; i++) {
    float a = (-90.0f + 180.0f * static_cast<float>(i) / static_cast<float>(H - 1)) * DEG_TO_RAD;
    float px = L + r * cosf(a), py = r * sinf(a);
    xs[n] = horizontal ? px : py;
    ys[n] = horizontal ? py : px;
    n++;
  }
  for (int i = 0; i < H && n < maxN; i++) {
    float a = (90.0f + 180.0f * static_cast<float>(i) / static_cast<float>(H - 1)) * DEG_TO_RAD;
    float px = -L + r * cosf(a), py = r * sinf(a);
    xs[n] = horizontal ? px : py;
    ys[n] = horizontal ? py : px;
    n++;
  }
  return n;
}

// shape.ts eyePoints: a capsule with an upper lid, a cheek and a bend. Top
// edge left to right, then the bottom edge back.
constexpr int EYE_STEPS = 16;
constexpr int EYE_POINTS = 2 * (EYE_STEPS + 1);
int eyePoints(float w, float h, float bend, float cover, float slant, float cheek,
              float* xs, float* ys) {
  float hw = fmaxf(w, 0.01f) * 0.5f, hh = fmaxf(h, 0.01f) * 0.5f;
  float r = fminf(hw, hh);
  float thin = fminf(hh * 2.0f, hw * 0.16f);   // a closed lid still leaves a line
  for (int i = 0; i <= EYE_STEPS; i++) {
    float x = hw * sinf((static_cast<float>(i) / EYE_STEPS - 0.5f) * static_cast<float>(PI));
    float u = x / hw;
    float cap = fmaxf(0.0f, fabsf(x) - (hw - r));
    float half = hh - r + sqrtf(fmaxf(0.0f, r * r - cap * cap));
    float t = -half, b = half;
    if (cheek > 0.0f) b = fminf(b, hh - cheek * hh * 2.0f * (1.0f - 0.6f * u * u));
    if (cover > 0.0f) t = fmaxf(t, -hh + cover * hh * 2.0f + slant * x);
    if (t > b - thin) {
      float mid = fmaxf(-half, fminf(half, (t + b) * 0.5f));
      float room = fminf(thin * 0.5f, half);
      t = mid - room;
      b = mid + room;
    }
    float lift = -bend * w * 0.42f * (0.5f - u * u);
    xs[i] = x;
    ys[i] = t + lift;
    xs[EYE_POINTS - 1 - i] = x;
    ys[EYE_POINTS - 1 - i] = b + lift;
  }
  return EYE_POINTS;
}

// ---------------------------------------------------------------------------
// engine.ts STATE_DEFS + expressions.ts LIBRARY
// ---------------------------------------------------------------------------

struct EyeDef { float w, h, tilt, open; };

struct StageDef {
  float offX, offY;
  float gazeYaw, gazePitch, gazeRoll;
  float split;
  EyeDef eyes[2];
  float morph;
  uint8_t fr, fg, fb;
  bool    hasGlow;
  uint8_t gr, gg, gb;
};

const StageDef DEFS[kPetStateCount] = {
  // egg
  { 0.0f,  0.04f,  0.0f,  18.0f, 0.0f, 12.0f,
    {{ 0.16f, 0.06f, 0.0f, 1.0f }, { 0.16f, 0.06f, 0.0f, 1.0f }}, 0.45f,
    0xD4, 0xC8, 0xB8, false, 0, 0, 0 },
  // coinling
  { 0.0f,  0.00f,  0.0f,  -8.0f, 0.0f, 16.0f,
    {{ 0.22f, 0.22f, 0.0f, 1.0f }, { 0.22f, 0.22f, 0.0f, 1.0f }}, 0.45f,
    0xF5, 0x9E, 0x0B, true,  0xFB, 0xBF, 0x24 },
  // hodler
  { 0.0f, -0.03f,  0.0f,   2.0f, 0.0f, 14.0f,
    {{ 0.22f, 0.09f, 0.0f, 1.0f }, { 0.22f, 0.09f, 0.0f, 1.0f }}, 0.45f,
    0x3B, 0x82, 0xF6, true,  0x60, 0xA5, 0xFA },
  // whale
  { 0.0f,  0.05f,  0.0f, -12.0f, 0.0f, 13.0f,
    {{ 0.14f, 0.09f, 0.0f, 1.0f }, { 0.14f, 0.09f, 0.0f, 1.0f }}, 0.55f,
    0x63, 0x66, 0xF1, true,  0x81, 0x8C, 0xF8 },
};

// expressions.ts LIBRARY: absolute gaze/split/eyes per face. The set and most
// of its proportions come from Bloub (github.com/jeremy-prt/bloub, MIT, (c)
// 2026 Jeremy Perret), with eye sizes halved for our ~0.5 body radius. Keep in
// step with the app.
struct Shape { float w, h, tilt, bend, cover, slant, cheek; };
struct ExprDef { float gazeYaw, gazePitch, gazeRoll, split; Shape eyes[2]; };

enum : int8_t {
  EX_NEUTRAL, EX_ATTENTIVE, EX_SURPRISED, EX_EXCITED, EX_HAPPY, EX_LAUGHING,
  EX_PROUD, EX_WINK, EX_CURIOUS, EX_CONFUSED, EX_SUSPICIOUS, EX_BORED, EX_SHY,
  EX_SCARED, EX_ANGRY, EX_SAD, EX_SLEEPY, EX_ASLEEP, EX_COUNT
};

const ExprDef EXPR[EX_COUNT] = {
  /* neutral    */ { 18, 19, -10, 15.46f, {{0.093f, 0.206f, 0}, {0.093f, 0.206f, 0}} },
  /* attentive  */ {  4,  5,  -4, 16.0f,  {{0.115f, 0.235f, 0}, {0.115f, 0.235f, 0}} },
  /* surprised  */ {  3, -3,   0, 19.0f,  {{0.215f, 0.235f, 0}, {0.215f, 0.235f, 0}} },
  /* excited    */ {  6, -14,  0, 19.5f,  {{0.2f, 0.28f, -10}, {0.2f, 0.28f, 10}} },
  /* happy      */ {  5,  9,   0, 17.5f,  {{0.15f, 0.21f, 4, 0, 0, 0, 0.46f}, {0.15f, 0.21f, -4, 0, 0, 0, 0.46f}} },
  /* laughing   */ {  4, 12,   0, 18.0f,  {{0.17f, 0.05f, 6, 1}, {0.17f, 0.05f, -6, 1}} },
  /* proud      */ {  5, 19,   0, 17.0f,  {{0.16f, 0.055f, 0, 0.7f}, {0.16f, 0.055f, 0, 0.7f}} },
  /* wink       */ { -5,  5,   7, 16.5f,  {{0.118f, 0.232f, 0}, {0.2f, 0.048f, 0, 0.75f}} },
  /* curious    */ { 16, -9, -15, 16.5f,  {{0.135f, 0.25f, -8}, {0.095f, 0.17f, -8}} },
  /* confused   */ { -14, 3,   8, 16.5f,  {{0.11f, 0.23f, -18}, {0.15f, 0.12f, 14, 0, 0.3f}} },
  /* suspicious */ { 10,  4,  -4, 17.0f,  {{0.15f, 0.15f, 0, 0, 0.46f, 0.16f}, {0.15f, 0.13f, 0, 0, 0.55f, 0, 0.16f}} },
  /* bored      */ { -20, 2,   0, 17.0f,  {{0.16f, 0.16f, 0, 0, 0.52f}, {0.16f, 0.16f, 0, 0, 0.52f}} },
  /* shy        */ { -19, -14, -7, 13.5f, {{0.078f, 0.125f, 0}, {0.078f, 0.125f, 0}} },
  /* scared     */ {  2, -16,  0, 20.5f,  {{0.14f, 0.27f, 0}, {0.14f, 0.27f, 0}} },
  /* angry      */ {  3,  4,   0, 16.5f,  {{0.17f, 0.18f, 0, 0, 0.42f, 0.62f}, {0.17f, 0.18f, 0, 0, 0.42f, -0.62f}} },
  /* sad        */ {  3, -13,  0, 16.5f,  {{0.14f, 0.215f, -14, 0, 0.24f, -0.38f}, {0.14f, 0.215f, 14, 0, 0.24f, 0.38f}} },
  /* sleepy     */ {  6, -9,  -3, 16.0f,  {{0.105f, 0.23f, 0, 0, 0.62f, -0.18f}, {0.105f, 0.23f, 0, 0, 0.62f, 0.18f}} },
  /* asleep     */ {  6, -9,  -3, 17.0f,  {{0.15f, 0.04f, 0, -0.85f}, {0.15f, 0.04f, 0, -0.85f}} },
};

// The face each mood rests on, in PetMoodId order.
const int8_t MOOD_FACE[kMoodCount] = { EX_NEUTRAL, EX_HAPPY, EX_EXCITED, EX_CURIOUS, EX_ASLEEP, EX_SAD };

enum : uint8_t { MOUTH_NONE, MOUTH_O, MOUTH_GRIN, MOUTH_TONGUE, MOUTH_WAVY, MOUTH_OPEN, MOUTH_CHEW };

// goofy.ts FACES: eyes (the gaze stays the mood's) plus a mouth, in PetFace order.
struct SillyFace { Shape eyes[2]; uint8_t mouth; };
const SillyFace SILLY[static_cast<size_t>(PetFace::COUNT)] = {
  /* none       */ { {{0, 0, 0}, {0, 0, 0}}, MOUTH_NONE },
  /* wow        */ { {{0.215f, 0.235f, 0}, {0.215f, 0.235f, 0}}, MOUTH_O },
  /* giggle     */ { {{0.17f, 0.05f, 6, 1}, {0.17f, 0.05f, -6, 1}}, MOUTH_GRIN },
  /* wink       */ { {{0.118f, 0.232f, 0}, {0.2f, 0.048f, 0, 0.75f}}, MOUTH_TONGUE },
  /* derp       */ { {{0.085f, 0.085f, 0}, {0.2f, 0.22f, 0}}, MOUTH_TONGUE },
  /* shy        */ { {{0.078f, 0.125f, 0}, {0.078f, 0.125f, 0}}, MOUTH_NONE },
  /* suspicious */ { {{0.15f, 0.15f, 0, 0, 0.46f, 0.16f}, {0.15f, 0.13f, 0, 0, 0.55f, 0, 0.16f}}, MOUTH_NONE },
  /* dizzy      */ { {{0.19f, 0.05f, 45}, {0.09f, 0.09f, 0}}, MOUTH_WAVY },
  /* grumpy     */ { {{0.17f, 0.18f, 0, 0, 0.42f, 0.62f}, {0.17f, 0.18f, 0, 0, 0.42f, -0.62f}}, MOUTH_WAVY },
  /* squished   */ { {{0.17f, 0.05f, -14}, {0.17f, 0.05f, 14}}, MOUTH_O },
  /* hungry     */ { {{0.15f, 0.2f, 0}, {0.15f, 0.2f, 0}}, MOUTH_O },
  /* open       */ { {{0.18f, 0.25f, 0}, {0.18f, 0.25f, 0}}, MOUTH_OPEN },
  /* chew       */ { {{0.17f, 0.05f, 6, 1}, {0.17f, 0.05f, -6, 1}}, MOUTH_CHEW },
  /* chomp      */ { {{0.17f, 0.05f, 6, 1}, {0.17f, 0.05f, -6, 1}}, MOUTH_O },
  /* sad        */ { {{0.14f, 0.215f, -14, 0, 0.24f, -0.38f}, {0.14f, 0.215f, 14, 0, 0.24f, 0.38f}}, MOUTH_NONE },
};

// PetCanvas reactions as keyframe tracks {time, scale, rotDeg}.
struct ReactKey { float t, s, r; };
const std::array<ReactKey, 4> KEYS_JUMP  = {{{0,1,0},{0.22f,1.28f,0},{0.45f,0.88f,0},{0.8f,1,0}}};
const std::array<ReactKey, 4> KEYS_SPIN  = {{{0,1,0},{0.12f,0.9f,0},{0.65f,1.08f,360},{0.9f,1,360}}};
const std::array<ReactKey, 7> KEYS_GLOW  = {{{0,1,0},{0.16f,1.16f,0},{0.34f,1.04f,0},{0.52f,1.14f,0},
                                             {0.70f,1.04f,0},{0.88f,1.12f,0},{1.08f,1,0}}};
const std::array<ReactKey, 9> KEYS_DANCE = {{{0,1,0},{0.11f,1.06f,-14},{0.22f,0.94f,14},{0.33f,1.06f,-14},
                                             {0.44f,0.94f,14},{0.55f,1.06f,-14},{0.66f,0.94f,14},
                                             {0.77f,1.04f,-8},{0.95f,1,0}}};

// The app's background names (features/pet/store.ts PetBackground); sky.cpp
// holds the matching colors in the same order.
const char* const SCENE_THEMES[FinagotchiPet::kSceneThemeCount] = {
  "default", "aurora", "sunset", "midnight", "galaxy", "gold",
};

} // namespace

// ---------------------------------------------------------------------------
// moments.ts — what the creature does on its own in each mood. Pure function
// of time and mood; the app and the site play the exact same animation.
// ---------------------------------------------------------------------------

namespace {

enum : uint8_t { OV_NONE = 0, OV_DOTS, OV_ZZZ, OV_SPARKLES, OV_TEAR };

struct Life {
  float dYaw, dPitch, dRoll;
  float open[2];
  float eyeScale, hop, sx, sy;
  uint8_t overlay;
  int8_t act;      // face acted on top of the mood's own, -1 = none
  uint8_t mouth;   // a mouth opened mid-performance
};

constexpr Life REST_LIFE = {0, 0, 0, {1, 1}, 1, 0, 1, 1, OV_NONE, -1, MOUTH_NONE};

inline float fracf(float x) { return x - floorf(x); }
inline float bump(float k) { return (k <= 0.0f || k >= 1.0f) ? 0.0f : sinf(static_cast<float>(PI) * k); }
inline float smooth(float k) { float x = clampf(k); return x * x * (3.0f - 2.0f * x); }
// Up over `rise` seconds from `from`, held, back down ending at `to`.
inline float held(float k, float from, float to, float rise = 0.25f) {
  return smooth((k - from) / rise) * (1.0f - smooth((k - (to - rise)) / rise));
}

void lifeHop(Life& l, float k, float height) {
  if (k <= 0.0f || k >= 1.0f) return;
  if (k < 0.18f) {
    float s = bump(k / 0.18f / 2.0f);
    l.sy *= 1.0f - 0.09f * s;
    l.sx *= 1.0f + 0.07f * s;
  } else if (k < 0.82f) {
    float a = (k - 0.18f) / 0.64f;
    l.hop -= height * sinf(static_cast<float>(PI) * a);
    l.sy *= 1.0f + 0.06f * bump(a);
    l.sx *= 1.0f - 0.04f * bump(a);
  } else {
    float s = bump((k - 0.82f) / 0.18f);
    l.sy *= 1.0f - 0.07f * s;
    l.sx *= 1.0f + 0.05f * s;
  }
}

constexpr float BEAT_BLINK = 0.08f;   // half a blink, seconds

// Wears `act` from `from` to `to`: both changes happen behind a blink, and the
// eyes open with a little pop.
void show(Life& l, float k, float from, float to, int8_t act) {
  if (k >= from && k < to) l.act = act;
  const float edges[2] = { from, to };
  for (float edge : edges) {
    float d = k - edge;
    if (fabsf(d) < BEAT_BLINK) {
      float lid = fabsf(d) / BEAT_BLINK;
      l.open[0] *= lid;
      l.open[1] *= lid;
    } else {
      l.eyeScale *= 1.0f + 0.12f * bump((d - BEAT_BLINK) / 0.28f);
    }
  }
}

void say(Life& l, float k, float from, float to, uint8_t mouth) {
  if (k >= from && k < to) l.mouth = mouth;
}

// One short performance each; `k` is seconds since it started.
enum Beat : uint8_t {
  B_WINK, B_LOOK, B_DOUBLETAKE, B_SIDEEYE, B_CURIOUS, B_PROUD, B_SIGH, B_THINK,
  B_LAUGH, B_SHY, B_CONFUSED, B_WIGGLE, B_STARSTRUCK, B_PEEK, B_DREAM,
  B_STARTLE, B_SNORE, B_HOPEFUL, B_SNIFF, B_SULK
};

void perform(uint8_t beat, Life& l, float k) {
  const float pi = static_cast<float>(PI);
  switch (beat) {
    case B_WINK:
      show(l, k, 0.1f, 1.4f, EX_WINK);
      say(l, k, 0.1f, 1.4f, MOUTH_TONGUE);
      l.dRoll += 9.0f * held(k, 0, 1.5f);
      break;
    case B_LOOK: {
      float a = k / 2.4f;
      l.dYaw += -32.0f * sinf(2 * pi * a) * bump(a);
      l.dPitch += -6.0f * bump(a);
      break;
    }
    case B_DOUBLETAKE: {   // glances away, looks back, only then does it register
      float away = held(k, 0, 1.35f, 0.3f);
      l.dYaw += -36.0f * away;
      l.dPitch += -5.0f * away;
      show(l, k, 1.55f, 2.7f, EX_SURPRISED);
      say(l, k, 1.55f, 2.7f, MOUTH_O);
      lifeHop(l, (k - 1.6f) / 0.5f, 0.08f);
      break;
    }
    case B_SIDEEYE:
      show(l, k, 0.1f, 2.9f, EX_SUSPICIOUS);
      l.dYaw += -34.0f * held(k, 0.45f, 1.6f, 0.3f) + 20.0f * held(k, 1.6f, 2.7f, 0.3f);
      break;
    case B_CURIOUS: {
      show(l, k, 0.1f, 2.8f, EX_CURIOUS);
      float other = held(k, 1.3f, 2.6f, 0.25f);
      l.dRoll += 30.0f * other;
      l.dYaw += -28.0f * other;
      break;
    }
    case B_PROUD: {
      show(l, k, 0.1f, 2.3f, EX_PROUD);
      say(l, k, 0.1f, 2.3f, MOUTH_GRIN);
      float puff = held(k, 0.2f, 2.2f, 0.4f);
      l.sy *= 1.0f + 0.045f * puff;
      l.sx *= 1.0f + 0.025f * puff;
      l.hop -= 0.02f * puff;
      if (k > 0.45f && k < 2.1f) l.overlay = OV_SPARKLES;
      break;
    }
    case B_SIGH: {
      show(l, k, 0.1f, 2.9f, EX_BORED);
      float in = bump((k - 0.4f) / 0.9f), out = bump((k - 1.3f) / 1.3f);
      l.sy *= 1.0f + 0.05f * in - 0.06f * out;
      l.sx *= 1.0f - 0.03f * in + 0.04f * out;
      l.dPitch -= 8.0f * out;
      break;
    }
    case B_THINK: {
      if (k >= 2.6f) break;
      float s = bump(k / 2.6f);
      l.dYaw += -20.0f * s;
      l.dPitch += 16.0f * s;
      l.overlay = OV_DOTS;
      break;
    }
    case B_LAUGH:
      show(l, k, 0.1f, 2.0f, EX_LAUGHING);
      say(l, k, 0.1f, 2.0f, MOUTH_GRIN);
      if (k > 0.2f && k < 2.0f) {
        l.hop -= 0.045f * sinf(pi * fracf((k - 0.2f) / 0.3f));
        l.dRoll += 6.0f * sinf((k - 0.2f) * 2 * pi / 0.6f);
      }
      break;
    case B_SHY: {
      show(l, k, 0.1f, 2.5f, EX_SHY);
      l.sy *= 1.0f - 0.04f * held(k, 0.1f, 2.5f, 0.4f);
      l.sx *= 1.0f - 0.02f * held(k, 0.1f, 2.5f, 0.4f);
      float up = held(k, 1.3f, 2.0f, 0.2f);   // one quick peek up at you
      l.dYaw += 20.0f * up;
      l.dPitch += 12.0f * up;
      break;
    }
    case B_CONFUSED:
      show(l, k, 0.1f, 2.5f, EX_CONFUSED);
      say(l, k, 0.1f, 2.5f, MOUTH_WAVY);
      l.dRoll += 11.0f * sinf(k * 2 * pi / 1.6f) * bump(k / 2.6f);
      break;
    case B_WIGGLE: {
      show(l, k, 0.1f, 1.9f, EX_HAPPY);
      say(l, k, 0.1f, 1.9f, MOUTH_GRIN);
      float s = bump(k / 2.0f);
      l.dRoll += 16.0f * sinf(k * 2 * pi / 0.55f) * s;
      l.sx *= 1.0f + 0.045f * sinf(k * 2 * pi / 0.275f) * s;
      break;
    }
    case B_STARSTRUCK:
      show(l, k, 0.1f, 1.8f, EX_SURPRISED);
      say(l, k, 0.1f, 1.8f, MOUTH_OPEN);
      lifeHop(l, (k - 0.2f) / 0.6f, 0.12f);
      break;
    case B_PEEK:   // opens one eye, checks you're there, goes back under
      show(l, k, 0.2f, 2.4f, EX_SLEEPY);
      if (k >= 0.2f && k < 2.4f) l.open[1] *= 0.1f;
      l.dYaw += -16.0f * held(k, 0.6f, 2.0f, 0.35f);
      break;
    case B_DREAM:
      show(l, k, 0.2f, 2.8f, EX_LAUGHING);
      say(l, k, 0.2f, 2.8f, MOUTH_GRIN);
      l.dRoll += 8.0f * held(k, 0.2f, 2.8f, 0.6f);
      break;
    case B_STARTLE:
      show(l, k, 0.1f, 1.5f, EX_SURPRISED);
      say(l, k, 0.1f, 1.5f, MOUTH_O);
      lifeHop(l, (k - 0.1f) / 0.5f, 0.1f);
      l.dYaw += -24.0f * held(k, 0.5f, 0.95f, 0.15f) + 24.0f * held(k, 0.95f, 1.4f, 0.15f);
      show(l, k, 1.5f, 3.0f, EX_SLEEPY);
      break;
    case B_SNORE: {
      if (k >= 3.2f) break;
      say(l, fmodf(k, 1.6f), 0.3f, 1.2f, MOUTH_O);
      float s = bump(fmodf(k, 1.6f) / 1.6f);
      l.sy *= 1.0f + 0.03f * s;
      l.sx *= 1.0f + 0.015f * s;
      break;
    }
    case B_HOPEFUL:
      show(l, k, 0.2f, 1.9f, EX_ATTENTIVE);
      l.dPitch += 6.0f * held(k, 0.2f, 1.9f) - 9.0f * held(k, 1.9f, 3.1f, 0.35f);
      break;
    case B_SNIFF: {
      float s = bump((k - 0.2f) / 0.9f);
      l.open[0] *= 1.0f - 0.75f * s;
      l.open[1] *= 1.0f - 0.75f * s;
      l.dYaw += 6.0f * sinf(k * 2 * pi / 0.2f) * s;
      l.hop -= 0.02f * bump(fracf(k / 0.45f)) * s;
      say(l, k, 0.2f, 1.1f, MOUTH_WAVY);
      break;
    }
    case B_SULK: {
      float s = held(k, 0.1f, 2.9f, 0.6f);
      l.dYaw += -26.0f * s;
      l.dPitch -= 6.0f * s;
      l.sy *= 1.0f - 0.035f * s;
      break;
    }
  }
}

// Which beats a mood plays, and how often. An odd number of beats, so taking
// every other one visits them all.
struct Repertoire { float every; uint8_t count; uint8_t beats[11]; };
const Repertoire REPERTOIRE[kMoodCount] = {
  /* calm    */ { 5.4f, 11, {B_WINK, B_CURIOUS, B_DOUBLETAKE, B_PROUD, B_SIDEEYE, B_SIGH, B_LAUGH, B_LOOK, B_SHY, B_THINK, B_CONFUSED} },
  /* happy   */ { 4.4f, 7, {B_LAUGH, B_WINK, B_WIGGLE, B_PROUD, B_CURIOUS, B_DOUBLETAKE, B_STARSTRUCK} },
  /* excited */ { 3.4f, 3, {B_LAUGH, B_STARSTRUCK, B_WIGGLE} },
  /* waiting */ { 4.6f, 5, {B_LOOK, B_CONFUSED, B_SIDEEYE, B_CURIOUS, B_SIGH} },
  /* sleepy  */ { 7.5f, 5, {B_SNORE, B_PEEK, B_DREAM, B_STARTLE, B_SNORE} },
  /* sad     */ { 6.0f, 3, {B_HOPEFUL, B_SNIFF, B_SULK} },
};
constexpr float BEAT_SECONDS = 3.2f;

Life lifeAt(PetMoodId mood, float t) {
  Life l = REST_LIFE;
  switch (mood) {
    case PetMoodId::MOOD_EXCITED:
      lifeHop(l, fracf(t / 1.4f) * 1.4f / 0.55f, 0.14f);
      l.eyeScale *= 1.0f + 0.06f * sinf(t * TWO_PI / 0.7f);
      l.overlay = OV_SPARKLES;
      break;
    case PetMoodId::MOOD_HAPPY:
      lifeHop(l, fmodf(t, 2.2f) / 0.7f, 0.07f);
      break;
    case PetMoodId::MOOD_WAITING:
      l.overlay = OV_DOTS;
      break;
    case PetMoodId::MOOD_SLEEPY: {
      float br = sinf(t * TWO_PI / 3.2f);
      l.sy *= 1.0f + 0.035f * br;
      l.sx *= 1.0f - 0.02f * br;
      l.overlay = OV_ZZZ;
      break;
    }
    case PetMoodId::MOOD_SAD:
      l.sy *= 0.97f;
      l.dPitch -= 4.0f;
      l.overlay = OV_TEAR;
      break;
    default: break;
  }

  size_t m = static_cast<size_t>(mood);
  const Repertoire& r = REPERTOIRE[m < kMoodCount ? m : 0];
  int n = static_cast<int>(floorf(t / r.every));
  float spare = fmaxf(0.0f, r.every - BEAT_SECONDS - 0.5f);
  float jitter = fracf(sinf(n * 12.9898f) * 43758.5453f);
  float k = t - n * r.every - (n == 0 ? 0.6f : 0.3f + jitter * spare);
  if (k >= -BEAT_BLINK && k < BEAT_SECONDS) perform(r.beats[(n * 2) % r.count], l, k);
  // A mood's own hop can land on top of a performance: never more than a squish.
  l.sx = clampf(l.sx, 0.91f, 1.09f);
  l.sy = clampf(l.sy, 0.91f, 1.09f);
  l.hop = fmaxf(-0.18f, l.hop);
  return l;
}

Life mixLife(const Life& a, const Life& b, float t) {
  if (t >= 1.0f) return b;
  Life l;
  l.dYaw = lerpf(a.dYaw, b.dYaw, t);
  l.dPitch = lerpf(a.dPitch, b.dPitch, t);
  l.dRoll = lerpf(a.dRoll, b.dRoll, t);
  l.open[0] = lerpf(a.open[0], b.open[0], t);
  l.open[1] = lerpf(a.open[1], b.open[1], t);
  l.eyeScale = lerpf(a.eyeScale, b.eyeScale, t);
  l.hop = lerpf(a.hop, b.hop, t);
  l.sx = lerpf(a.sx, b.sx, t);
  l.sy = lerpf(a.sy, b.sy, t);
  l.overlay = t < 0.5f ? a.overlay : b.overlay;
  l.act = t < 0.5f ? a.act : b.act;
  l.mouth = t < 0.5f ? a.mouth : b.mouth;
  return l;
}

constexpr float Z_SHAPE[10][2] = {
  {-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, -0.28f}, {-0.12f, 0.28f}, {0.5f, 0.28f},
  {0.5f, 0.5f}, {-0.5f, 0.5f}, {-0.5f, 0.28f}, {0.12f, -0.28f}, {-0.5f, -0.28f},
};

} // namespace

// ---------------------------------------------------------------------------
// FinagotchiPet
// ---------------------------------------------------------------------------

void FinagotchiPet::begin(TFT_eSPI* display, float scale) {
  tft = display;
  R = scale;
  buildTables();
  buildBlinks();
  spr.reset(new TFT_eSprite(tft));
  spr->setColorDepth(16);
  // The sprite competes with the BLE stack, the now-resident Wi-Fi driver
  // (~35 KB — it is never de-initialized, see wifiRejoin), LVGL and the two
  // task stacks. 160x160 (51 KB) is what leaves real headroom on this
  // budget; the screen draws the rest of the same sky around it. Step down
  // further if even this does not fit.
  int side = 160;
  while (side >= 160 && spr->createSprite(side, side) == nullptr) side -= 40;
  Serial.printf("Pet sprite %dx%d, heap free %u\n", side, side,
                ESP.getFreeHeap());
  setSceneTheme(0);   // app default background
  activity = AmbientActivity::NONE;
  activityMoodOwned = false;
  nextActivity = 8.0f + rngNext() * 4.0f;
}

void FinagotchiPet::setSceneTheme(uint8_t id) {
  if (id >= kSceneThemeCount) id = 0;
  curTheme = id;
  sky::setTheme(id);
}

const char* FinagotchiPet::sceneThemeName(uint8_t id) {
  return SCENE_THEMES[id < kSceneThemeCount ? id : 0];
}

int FinagotchiPet::sceneThemeForName(const char* name) {
  for (uint8_t i = 0; i < kSceneThemeCount; i++)
    if (strcmp(name, SCENE_THEMES[i]) == 0) return i;
  return -1;
}

void FinagotchiPet::end() {
  spr.reset();
}

uint8_t* FinagotchiPet::frameBuffer() {
  if (!spr || !spr->created()) return nullptr;
  return static_cast<uint8_t*>(spr->getPointer());
}

int16_t FinagotchiPet::frameWidth() const {
  return spr ? spr->width() : 0;
}

int16_t FinagotchiPet::frameHeight() const {
  return spr ? spr->height() : 0;
}

void FinagotchiPet::setState(PetState id, float nowSec) {
  if (id == cur || id >= PetState::PET_STATE_COUNT) return;
  if (id > cur) burstT = nowSec;   // LevelUpAnimation trigger (stage up only)
  fromPose = poseAt(nowSec);       // departFige: morph from the visible pose
  hasFrom = true;
  cur = id;
  tCur = nowSec;
}

bool FinagotchiPet::evolve(float nowSec) {
  if (cur >= PetState::PET_WHALE) return false;
  setState(static_cast<PetState>(static_cast<uint8_t>(cur) + 1), nowSec);
  return true;
}

void FinagotchiPet::setLook(float yawDeg, float pitchDeg, float nowSec) {
  float k = clampf((nowSec - lookAtT) / 0.24f);
  float e = easeOutQuint(k);
  lookPrevYaw = lerpf(lookPrevYaw, lookYaw, e);
  lookPrevPitch = lerpf(lookPrevPitch, lookPitch, e);
  lookPrevMix = lerpf(lookPrevMix, lookMix, e);
  lookPrevWander = lerpf(lookPrevWander, lookWander, e);

  lookYaw = clampf(yawDeg, -30.0f, 30.0f);
  lookPitch = clampf(pitchDeg, -25.0f, 25.0f);
  lookMix = 0.85f;
  lookWander = 0.0f;
  lookAtT = nowSec;
}

void FinagotchiPet::clearLook(float nowSec) {
  float k = clampf((nowSec - lookAtT) / 0.24f);
  float e = easeOutQuint(k);
  lookPrevYaw = lerpf(lookPrevYaw, lookYaw, e);
  lookPrevPitch = lerpf(lookPrevPitch, lookPitch, e);
  lookPrevMix = lerpf(lookPrevMix, lookMix, e);
  lookPrevWander = lerpf(lookPrevWander, lookWander, e);

  lookYaw = 0.0f;
  lookPitch = 0.0f;
  lookMix = 0.0f;
  lookWander = 1.0f;
  lookAtT = nowSec;
}

void FinagotchiPet::setMood(PetMoodId m, float nowSec) {
  if (m >= PetMoodId::MOOD_COUNT) return;
  if (activityMoodOwned) {
    activityMoodOwned = false;
    activity = AmbientActivity::NONE;
    nextActivity = nowSec + 8.0f + rngNext() * 8.0f;
  }
  if (m == curMood) return;
  prevMood = curMood;
  curMood = m;
  moodAtT = nowSec;
}

void FinagotchiPet::setItem(PetItem i) {
  // Unknown ids (from a newer app) degrade to none instead of misrendering.
  curItem = i < PetItem::ITEM_COUNT ? i : PetItem::ITEM_NONE;
}

void FinagotchiPet::setPreview(PetItem item, PetMoodId mood, float nowSec) {
  if (mood >= PetMoodId::MOOD_COUNT || item >= PetItem::ITEM_COUNT) return;
  if (activity != AmbientActivity::NONE) activityStop(nowSec);
  PetMoodId before = previewOn ? previewMood : curMood;
  if (mood != before || !previewOn) {
    previewFrom = before;
    previewAtT = nowSec;
  }
  previewOn = true;
  previewItem = item;
  previewMood = mood;
}

void FinagotchiPet::clearPreview(float nowSec) {
  if (!previewOn) return;
  previewOn = false;
  if (previewMood != curMood) {   // blend back from what was on screen
    prevMood = previewMood;
    moodAtT = nowSec;
  }
}

void FinagotchiPet::react(PetReaction r, float nowSec) {
  if (r > PetReaction::REACT_DANCE) return;
  if (activity != AmbientActivity::NONE) activityStop(nowSec);
  reaction = r;
  reactT = nowSec;
}

void FinagotchiPet::poke(uint8_t combo, float nowSec) {
  if (activity != AmbientActivity::NONE) activityStop(nowSec);
  pokeCombo = combo < 1 ? 1 : (combo > 5 ? 5 : combo);
  pokeT = nowSec;
}

void FinagotchiPet::showFace(PetFace face, float seconds, float nowSec) {
  if (face >= PetFace::COUNT) return;
  if (activity != AmbientActivity::NONE) activityStop(nowSec);
  heldFace = face;
  heldUntil = nowSec + seconds;
}

void FinagotchiPet::eat(float nowSec) {
  if (activity != AmbientActivity::NONE) activityStop(nowSec);
  eatAtT = nowSec;
  heldUntil = 0.0f;
}

PetFace FinagotchiPet::faceAt(float nowSec) const {
  if (eating(nowSec)) {
    float t = nowSec - eatAtT;
    if (t < 0.45f) return PetFace::HUNGRY;
    if (t < EAT_BITE) return PetFace::OPEN;
    if (t < 2.35f) return static_cast<int>((t - EAT_BITE) / 0.17f) % 2 ? PetFace::CHOMP : PetFace::CHEW;
    return PetFace::GIGGLE;
  }
  return nowSec < heldUntil ? heldFace : PetFace::NONE;
}

// PetMouth.tsx, in units of R under the eyes (the face anchor), so it turns
// with the head.
void FinagotchiPet::drawMouth(uint8_t mouth, const Anchor& an) {
  if (mouth == MOUTH_NONE) return;
  const uint16_t navy = spr->color565(0x0B, 0x22, 0x53);
  const uint16_t tongue = spr->color565(0xFF, 0x7A, 0x8A);
  constexpr int MAX_PTS = 48;
  float ux[MAX_PTS], uy[MAX_PTS], xs[MAX_PTS], ys[MAX_PTS];
  int n = 0;
  auto add = [&](float x, float y) { if (n < MAX_PTS) { ux[n] = x; uy[n] = y; n++; } };
  auto quad = [&](float x0, float y0, float cx, float cy, float x1, float y1, int steps) {
    for (int i = 1; i <= steps; i++) {
      float t = static_cast<float>(i) / steps, u = 1.0f - t;
      add(u * u * x0 + 2 * u * t * cx + t * t * x1, u * u * y0 + 2 * u * t * cy + t * t * y1);
    }
  };
  auto ellipse = [&](float cx, float cy, float rx, float ry) {
    for (int i = 0; i < 24; i++) {
      float a = i / 24.0f * TWO_PI;
      add(cx + rx * cosf(a), cy + ry * sinf(a));
    }
  };
  auto fill = [&](uint16_t color) {
    for (int i = 0; i < n; i++) anchorPoint(an, ux[i], uy[i], xs[i], ys[i]);
    fillPolyN(xs, ys, n, color);
    n = 0;
  };
  // A round-capped line along the points collected so far.
  auto stroke = [&](float width, uint16_t color) {
    for (int i = 0; i < n; i++) anchorPoint(an, ux[i], uy[i], xs[i], ys[i]);
    float half = width * R * 0.5f;
    for (int i = 0; i + 1 < n; i++) {
      float dxs = xs[i + 1] - xs[i], dys = ys[i + 1] - ys[i];
      float len = hypotf(dxs, dys);
      if (len < 0.01f) continue;
      float nx = -dys / len * half, ny = dxs / len * half;
      float qx[4] = { xs[i] + nx, xs[i + 1] + nx, xs[i + 1] - nx, xs[i] - nx };
      float qy[4] = { ys[i] + ny, ys[i + 1] + ny, ys[i + 1] - ny, ys[i] - ny };
      fillPolyN(qx, qy, 4, color);
    }
    for (int i = 0; i < n; i++) fillEllipse(xs[i], ys[i], half, half, color);
    n = 0;
  };

  switch (mouth) {
    case MOUTH_O:
      ellipse(0, 0.23f, 0.07f, 0.07f);
      fill(navy);
      break;
    case MOUTH_GRIN:
      for (int i = 0; i <= 16; i++) {   // flat top, round bottom
        float a = i / 16.0f * static_cast<float>(PI);
        add(0.14f * cosf(a), 0.19f + 0.13f * sinf(a));
      }
      fill(navy);
      add(-0.07f, 0.295f);
      quad(-0.07f, 0.295f, 0, 0.235f, 0.07f, 0.295f, 8);
      quad(0.07f, 0.295f, 0, 0.34f, -0.07f, 0.295f, 8);
      fill(tongue);
      break;
    case MOUTH_TONGUE:
      add(-0.01f, 0.24f);
      quad(-0.01f, 0.24f, -0.01f, 0.37f, 0.055f, 0.35f, 8);
      quad(0.055f, 0.35f, 0.115f, 0.33f, 0.09f, 0.22f, 8);
      fill(tongue);
      add(-0.12f, 0.21f);
      quad(-0.12f, 0.21f, 0, 0.31f, 0.12f, 0.21f, 10);
      stroke(0.035f, navy);
      break;
    case MOUTH_WAVY:
      add(-0.14f, 0.25f);
      for (int i = 0; i < 4; i++) {
        float x = -0.14f + 0.07f * i;
        quad(x, 0.25f, x + 0.035f, i % 2 ? 0.31f : 0.19f, x + 0.07f, 0.25f, 5);
      }
      stroke(0.035f, navy);
      break;
    case MOUTH_OPEN:
      ellipse(0, 0.27f, 0.18f, 0.19f);
      fill(navy);
      add(-0.11f, 0.39f);
      quad(-0.11f, 0.39f, 0, 0.28f, 0.11f, 0.39f, 10);
      quad(0.11f, 0.39f, 0, 0.50f, -0.11f, 0.39f, 10);
      fill(tongue);
      break;
    case MOUTH_CHEW:
      add(-0.15f, 0.23f);
      quad(-0.15f, 0.23f, 0, 0.35f, 0.15f, 0.23f, 12);
      quad(0.15f, 0.23f, 0, 0.27f, -0.15f, 0.23f, 12);
      fill(navy);
      break;
  }
}

void FinagotchiPet::activityStop(float nowSec) {
  if (activityMoodOwned) {
    activityMoodOwned = false;
    setMood(activityReturnMood, nowSec);
  }
  activity = AmbientActivity::NONE;
  activityAt = nowSec;
  nextActivity = nowSec + 8.0f + rngNext() * 8.0f;
}

void FinagotchiPet::setAmbientActivities(bool enabled, float nowSec) {
  if (enabled == ambientEnabled) return;
  ambientEnabled = enabled;
  if (!enabled && activity != AmbientActivity::NONE) activityStop(nowSec);
  if (enabled) nextActivity = nowSec + 6.0f + rngNext() * 4.0f;
}

void FinagotchiPet::updateActivity(float nowSec) {
  if (!ambientEnabled || previewOn) return;
  if (activity != AmbientActivity::NONE) {
    if (nowSec - activityAt >= 5.0f) activityStop(nowSec);
    return;
  }
  if (reaction != PetReaction::REACT_NONE || nowSec < nextActivity) return;

  float pick = rngNext();
  if (pick < 0.34f) {
    activity = AmbientActivity::SLEEP;
    activityAt = nowSec;
    activityReturnMood = curMood;
    setMood(PetMoodId::MOOD_SLEEPY, nowSec);
    activityMoodOwned = true;
    Serial.println("Pet activity: nap");
  } else if (pick < 0.68f) {
    activity = AmbientActivity::GAME;
    activityAt = nowSec;
    activityReturnMood = curMood;
    setMood(PetMoodId::MOOD_EXCITED, nowSec);
    activityMoodOwned = true;
    Serial.println("Pet activity: controller game");
  } else {
    reaction = pick < 0.86f ? PetReaction::REACT_DANCE : PetReaction::REACT_JUMP;
    reactT = nowSec;
    nextActivity = nowSec + 8.0f + rngNext() * 8.0f;
    Serial.println(reaction == PetReaction::REACT_DANCE ? "Pet activity: dance"
                                                       : "Pet activity: jump");
  }
}

void FinagotchiPet::setSyncWait(bool on, float nowSec) {
  if (on == syncWait) return;
  syncWait = on;
  if (on) {
    preSyncMood = curMood;
    setMood(PetMoodId::MOOD_WAITING, nowSec);
  } else {
    setMood(preSyncMood, nowSec);
  }
}


FinagotchiPet::Pose FinagotchiPet::poseFor(PetState id) const {
  const size_t idx = static_cast<size_t>(id);
  const StageDef& d = DEFS[idx];
  Pose p;
  memcpy(p.radii, gRadii[idx], sizeof(p.radii));
  p.offX = d.offX; p.offY = d.offY;
  p.gazeYaw = d.gazeYaw; p.gazePitch = d.gazePitch; p.gazeRoll = d.gazeRoll;
  p.split = d.split;
  for (int e = 0; e < 2; e++) {
    p.eyes[e] = { d.eyes[e].w, d.eyes[e].h, d.eyes[e].tilt, d.eyes[e].open, 0, 0, 0, 0 };
  }
  p.eyeAlpha = 1.0f;
  p.bodyAlpha = 1.0f;
  p.fr = d.fr; p.fg = d.fg; p.fb = d.fb;
  p.gr = d.gr; p.gg = d.gg; p.gb = d.gb;
  p.hasGlow = d.hasGlow;
  return p;
}

// Pose at time t: state morph (same-angle radii lerp, shape.ts blend), then
// the expression override (expressions.ts blendExpression over 0.45 s).
FinagotchiPet::Pose FinagotchiPet::poseAt(float nowSec) const {
  Pose to = poseFor(cur);
  Pose p = to;

  float morph = DEFS[static_cast<size_t>(cur)].morph;
  float k = (nowSec - tCur) / morph;
  if (k < 1.0f && hasFrom) {
    float t = easeOutQuint(clampf(k));
    for (int i = 0; i < NRAD; i++) p.radii[i] = lerpf(fromPose.radii[i], to.radii[i], t);
    p.offX = lerpf(fromPose.offX, to.offX, t);
    p.offY = lerpf(fromPose.offY, to.offY, t);
    p.fr = lerpf(fromPose.fr, to.fr, t);
    p.fg = lerpf(fromPose.fg, to.fg, t);
    p.fb = lerpf(fromPose.fb, to.fb, t);
    p.gr = lerpf(fromPose.gr, to.gr, t);
    p.gg = lerpf(fromPose.gg, to.gg, t);
    p.gb = lerpf(fromPose.gb, to.gb, t);
    // blendPose: glowColor = t < 0.5 ? a : b (no glow until mid-morph)
    p.hasGlow = t < 0.5f ? fromPose.hasGlow : to.hasGlow;
  }

  // Expression override (engine.ts posed(): expr replaces gaze/split/eyes).
  const ExprDef& ea = EXPR[MOOD_FACE[static_cast<size_t>(previewOn ? previewFrom : prevMood)]];
  const ExprDef& eb = EXPR[MOOD_FACE[static_cast<size_t>(previewOn ? previewMood : curMood)]];
  float me = easeOutQuint(clampf((nowSec - (previewOn ? previewAtT : moodAtT)) / 0.45f));
  p.gazeYaw = lerpf(ea.gazeYaw, eb.gazeYaw, me);
  p.gazePitch = lerpf(ea.gazePitch, eb.gazePitch, me);
  p.gazeRoll = lerpf(ea.gazeRoll, eb.gazeRoll, me);
  p.split = lerpf(ea.split, eb.split, me);
  for (int e = 0; e < 2; e++) {
    const Shape& a = ea.eyes[e];
    const Shape& b = eb.eyes[e];
    p.eyes[e] = { lerpf(a.w, b.w, me), lerpf(a.h, b.h, me), lerpf(a.tilt, b.tilt, me), 1.0f,
                  lerpf(a.bend, b.bend, me), lerpf(a.cover, b.cover, me),
                  lerpf(a.slant, b.slant, me), lerpf(a.cheek, b.cheek, me) };
  }
  return p;
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

// unit (ball-radius) coords -> screen, with reaction rotation/scale.
void FinagotchiPet::mapPoint(float ux, float uy, float rotC, float rotS,
                             float scale, float cx, float cy,
                             float& sx, float& sy) const {
  float x = ux * R * scale;
  float y = uy * R * scale;
  sx = cx + x * rotC - y * rotS;
  sy = cy + x * rotS + y * rotC;
}

// Sphere-projected eye (face.ts eyePoses + engine.ts composeFrame matrix),
// blink squish, alpha approximated by blending toward the body color.
void FinagotchiPet::drawEye(const Pose& p, const EyePose& e, const EyeCfg& cfg,
                            float lid, float rotC, float rotS, float scale,
                            float cx, float cy, uint16_t bodyColor,
                            float msx, float msy, float eyeScale, float openMul) {
  if (e.depth <= 0.02f) return;

  float fit = radiusAt(p.radii, atan2f(e.y, e.x));   // sil.rot = 0
  float phi = cfg.tilt * DEG_TO_RAD;
  float cp = cosf(phi), sp = sinf(phi);
  float ax = e.a * cp + e.c * sp;
  float ay = e.b * cp + e.d * sp;
  float cxx = -e.a * sp + e.c * cp;
  float cyy = -e.b * sp + e.d * cp;
  float k = blinkScale(fminf(lid, cfg.open * openMul));

  float alpha = clampf(p.eyeAlpha * e.depth / 0.12f);
  // PetEyes fill is #f5f5f5; blend toward the body for the alpha fade.
  float er = 0xF5 * alpha + p.fr * (1.0f - alpha);
  float eg = 0xF5 * alpha + p.fg * (1.0f - alpha);
  float eb = 0xF5 * alpha + p.fb * (1.0f - alpha);
  uint16_t col = spr->color565(static_cast<uint8_t>(er), static_cast<uint8_t>(eg), static_cast<uint8_t>(eb));

  float tx = cx + e.x * fit * msx;
  float ty = cy + e.y * fit * msy;

  float lx[EYE_POINTS], ly[EYE_POINTS];
  float w = cfg.w * eyeScale * R * scale, h = cfg.h * eyeScale * R * scale;
  int n = (fabsf(cfg.bend) < 0.01f && cfg.cover < 0.01f && cfg.cheek < 0.01f)
              ? capsulePoints(w, h, lx, ly, EYE_POINTS)
              : eyePoints(w, h, cfg.bend, cfg.cover, cfg.slant, cfg.cheek, lx, ly);

  float exs[EYE_POINTS], eys[EYE_POINTS];
  for (int i = 0; i < n; i++) {
    float X = ax * lx[i] + cxx * ly[i] + tx;
    float Y = ay * k * lx[i] + cyy * k * ly[i] + ty;
    exs[i] = cx + (X - cx) * rotC - (Y - cy) * rotS;
    eys[i] = cy + (X - cx) * rotS + (Y - cy) * rotC;
  }
  fillPolyN(exs, eys, n, col);
}

// Scanline polygon fill (even-odd) with smooth edges: four sub-rows per pixel
// row, fractional span ends. Writes straight into the sprite's big-endian
// framebuffer, so a translucent fill blends with the sky behind it.
void FinagotchiPet::fillPolyN(const float* xs, const float* ys, int n,
                              uint16_t color, uint8_t alpha) {
  constexpr int MAX_W = 160, SUB = 4, MAX_CROSS = 12;
  const int W = spr->width(), H = spr->height();
  uint16_t* fb = static_cast<uint16_t*>(spr->getPointer());
  if (!fb || W > MAX_W) return;

  float top = ys[0], bottom = ys[0];
  for (int i = 1; i < n; i++) { top = fminf(top, ys[i]); bottom = fmaxf(bottom, ys[i]); }
  int y0 = static_cast<int>(floorf(top)), y1 = static_cast<int>(floorf(bottom));
  if (y0 < 0) y0 = 0;
  if (y1 > H - 1) y1 = H - 1;

  const uint32_t cr = color >> 11, cg = (color >> 5) & 63, cb = color & 31;
  const uint16_t solid = static_cast<uint16_t>(color << 8 | color >> 8);
  uint16_t cover[MAX_W + 1];   // 256 = fully inside

  for (int y = y0; y <= y1; y++) {
    int from = W, to = -1;
    memset(cover, 0, sizeof(cover));
    for (int s = 0; s < SUB; s++) {
      float sy = y + (s + 0.5f) / SUB;
      float cross[MAX_CROSS];
      int hits = 0;
      for (int i = 0, j = n - 1; i < n; j = i++) {
        if ((ys[i] > sy) == (ys[j] > sy) || hits == MAX_CROSS) continue;
        float x = xs[i] + (sy - ys[i]) * (xs[j] - xs[i]) / (ys[j] - ys[i]);
        int k = hits++;
        while (k > 0 && cross[k - 1] > x) { cross[k] = cross[k - 1]; k--; }
        cross[k] = x;
      }
      for (int k = 0; k + 1 < hits; k += 2) {
        float a = clampf(cross[k], 0.0f, static_cast<float>(W));
        float b = clampf(cross[k + 1], 0.0f, static_cast<float>(W));
        if (b <= a) continue;
        int ia = static_cast<int>(a), ib = static_cast<int>(b);
        constexpr float FULL = 256.0f / SUB;
        if (ia == ib) {
          cover[ia] += static_cast<uint16_t>((b - a) * FULL);
        } else {
          cover[ia] += static_cast<uint16_t>((ia + 1 - a) * FULL);
          for (int x = ia + 1; x < ib; x++) cover[x] += 256 / SUB;
          cover[ib] += static_cast<uint16_t>((b - ib) * FULL);
        }
        if (ia < from) from = ia;
        if (ib > to) to = ib;
      }
    }
    if (to > W - 1) to = W - 1;
    uint16_t* line = fb + y * W;
    for (int x = from; x <= to; x++) {
      uint32_t a = cover[x] * (alpha + 1u) >> 8;
      if (a == 0) continue;
      if (a >= 252) { line[x] = solid; continue; }
      uint16_t under = static_cast<uint16_t>(line[x] << 8 | line[x] >> 8);
      uint32_t r = ((under >> 11) * (256 - a) + cr * a + 128) >> 8;
      uint32_t g = (((under >> 5) & 63) * (256 - a) + cg * a + 128) >> 8;
      uint32_t b = ((under & 31) * (256 - a) + cb * a + 128) >> 8;
      uint16_t v = static_cast<uint16_t>(r << 11 | g << 5 | b);
      line[x] = static_cast<uint16_t>(v << 8 | v >> 8);
    }
  }
}

void FinagotchiPet::fillEllipse(float cx, float cy, float rx, float ry,
                                uint16_t color, uint8_t alpha) {
  float xs[24], ys[24];
  for (int i = 0; i < 24; i++) {
    float t = static_cast<float>(i) / 24.0f * TWO_PI;
    xs[i] = cx + rx * cosf(t);
    ys[i] = cy + ry * sinf(t);
  }
  fillPolyN(xs, ys, 24, color, alpha);
}

// ---------------------------------------------------------------------------
// Accessory anchors (engine.ts composeAnchors/composeShirt).
// Artwork (PetAccessory.tsx) is drawn around the origin in units of R and
// mapped through a per-frame anchor matrix derived from the same pose math
// that places the eyes, so cosmetics track posture, gaze and breath instead
// of floating at fixed canvas fractions.
// ---------------------------------------------------------------------------

namespace {

constexpr float REF_RADIUS = 0.5f;          // artwork reference body radius
constexpr float GLASSES_REST_HALF_SEP = 0.22f;  // lens centers rest at ±0.22R
// Low on the right side, clear of the eyes that rest up and to the right.
constexpr float CHEEK_DIR_X = 0.866f, CHEEK_DIR_Y = 0.5f;

// Fitted tee outline as (screen-deg, scale-toward-center) pairs; y-down,
// 90° = bottom. Hem at 0.95 leaves a body-colored hem line; sleeves at 1.16.
constexpr float SHIRT_OUTLINE[15][2] = {
  {15, 0.90f}, {18, 1.24f}, {38, 1.24f}, {46, 0.93f},     // collar, sleeve, underarm (right)
  {54, 0.95f}, {66, 0.95f}, {78, 0.95f}, {90, 0.95f},     // hem follows the silhouette
  {102, 0.95f}, {114, 0.95f}, {126, 0.95f},
  {134, 0.93f}, {142, 1.24f}, {162, 1.24f}, {165, 0.90f}, // underarm, sleeve, collar (left)
};
constexpr float SHIRT_COLLAR[2][2] = { {18, 0.87f}, {162, 0.87f} };

// c1 blended toward c2 by t — the app's rgba()/opacity artwork, flattened.
uint16_t blend565(TFT_eSprite* spr, uint8_t r1, uint8_t g1, uint8_t b1,
                  uint8_t r2, uint8_t g2, uint8_t b2, float t) {
  return spr->color565(
      static_cast<uint8_t>(r1 + (r2 - r1) * t),
      static_cast<uint8_t>(g1 + (g2 - g1) * t),
      static_cast<uint8_t>(b1 + (b2 - b1) * t));
}

} // namespace

void FinagotchiPet::anchorPoint(const Anchor& an, float ux, float uy,
                                float& sx, float& sy) const {
  sx = an.e + (an.a * ux + an.c * uy) * R;
  sy = an.f + (an.b * ux + an.d * uy) * R;
}

// Anchor matrix for the current item. eyeX/eyeY are the live eye centers
// (screen space); eyesOk = both eyes rendered this frame. Returns false when
// the anchor doesn't exist (glasses with no visible eyes).
bool FinagotchiPet::anchorFor(const Pose& p, const float eyeX[2],
                              const float eyeY[2], bool eyesOk,
                              float gazeRoll, float breath,
                              float rotC, float rotS, float rRotDeg,
                              float rScale, float cx, float cy,
                              Anchor& out) const {
  const float rRotRad = rRotDeg * DEG_TO_RAD;

  // Contour radius along a unit direction. The screen position re-applies
  // the reaction rotation via mapPoint, so subtract it here (fitAt).
  auto fitAt = [&](float dx, float dy) {
    float angle = fmodf(atan2f(dy, dx) - rRotRad, TWO_PI);
    if (angle < 0.0f) angle += TWO_PI;
    return radiusAt(p.radii, angle);
  };
  // Artwork scale for a direction: body size relative to the reference body.
  auto sizeAt = [&](float dx, float dy) {
    return clampf(fitAt(dx, dy) / REF_RADIUS, 0.7f, 1.4f);
  };
  // Screen point on the body contour (breath on y + reaction, like the body).
  auto contour = [&](float dx, float dy, float frac, float& sx, float& sy) {
    float fit = fitAt(dx, dy);
    mapPoint(dx * fit * frac, dy * fit * frac * breath, rotC, rotS, rScale,
             cx, cy, sx, sy);
  };
  auto matrix = [](float x, float y, float theta, float sx, float sy,
                   Anchor& an) {
    float c = cosf(theta), s = sinf(theta);
    an.a = sx * c; an.b = sx * s; an.c = -sy * s; an.d = sy * c;
    an.e = x;      an.f = y;
  };

  const float roll = (gazeRoll + rRotDeg) * DEG_TO_RAD;
  float x, y, s;

  switch (shownItem()) {
    case PetItem::ITEM_GLASSES: {   // face anchor
      if (!eyesOk) return false;
      float mx = (eyeX[0] + eyeX[1]) * 0.5f;
      float my = (eyeY[0] + eyeY[1]) * 0.5f;
      float tilt = atan2f(eyeY[1] - eyeY[0], eyeX[1] - eyeX[0]);
      float sep = hypotf(eyeX[1] - eyeX[0], eyeY[1] - eyeY[0]) * 0.5f;
      // Same scale on both axes so the lenses stay round when the head turns.
      float s2 = clampf(sep / (GLASSES_REST_HALF_SEP * R), 0.7f, 1.2f);
      matrix(mx, my, tilt, s2, s2, out);   // lands the lenses on the eyes
      return true;
    }
    case PetItem::ITEM_CROWN:       // headTop
    case PetItem::ITEM_HALO:        // aboveHead
      contour(0.0f, -1.0f, 1.0f, x, y);
      s = breath * sizeAt(0.0f, -1.0f) * rScale;
      if (shownItem() == PetItem::ITEM_HALO)   // a jump must not push it off the sprite
        y = fmaxf(y - 0.18f * R * s, 0.10f * R * s + 1.0f);
      matrix(x, y, roll, s, s, out);
      return true;
    case PetItem::ITEM_BOWTIE:      // chest, just under the eyes
      contour(0.0f, 1.0f, 0.4f, x, y);
      if (eyesOk) {   // low-set eyes push it down so it never covers them
        float lx, ly;
        contour(0.0f, 1.0f, 0.74f, lx, ly);
        y = fminf(fmaxf(y, fmaxf(eyeY[0], eyeY[1]) + 0.25f * R), ly);
      }
      s = breath * sizeAt(0.0f, 1.0f) * rScale;
      matrix(x, y, roll, s, s, out);
      return true;
    case PetItem::ITEM_TSHIRT:      // emblem rides the torso anchor
      contour(0.0f, 1.0f, 0.42f, x, y);
      s = breath * sizeAt(0.0f, 1.0f) * rScale;
      matrix(x, y, roll, s, s, out);
      return true;
    case PetItem::ITEM_DIAMOND:     // cheek
      contour(CHEEK_DIR_X, CHEEK_DIR_Y, 0.95f, x, y);
      s = breath * sizeAt(CHEEK_DIR_X, CHEEK_DIR_Y) * rScale;
      matrix(x, y, roll, s, s, out);
      return true;
    default:
      return false;
  }
}

// PetAccessory.tsx artwork, drawn around the origin (the anchor point) in
// units of R and mapped through the anchor matrix.
void FinagotchiPet::drawItem(const Anchor& an) {
  float xs[34], ys[34];
  auto fillArt = [&](const float* ux, const float* uy, int n, uint16_t color) {
    for (int i = 0; i < n; i++) anchorPoint(an, ux[i], uy[i], xs[i], ys[i]);
    fillPolyN(xs, ys, n, color);
  };
  // Ellipse as a 16-gon so anchor rotation/scale applies.
  auto fillEllipseArt = [&](float ecx, float ecy, float erx, float ery,
                            uint16_t color) {
    for (int i = 0; i < 16; i++) {
      float t = static_cast<float>(i) / 16.0f * TWO_PI;
      anchorPoint(an, ecx + erx * cosf(t), ecy + ery * sinf(t), xs[i], ys[i]);
    }
    fillPolyN(xs, ys, 16, color);
  };
  // ~2 px stroke between two artwork points.
  auto strokeArt = [&](float x0, float y0, float x1, float y1, uint16_t color) {
    float ax, ay, bx, by;
    anchorPoint(an, x0, y0, ax, ay);
    anchorPoint(an, x1, y1, bx, by);
    spr->drawLine(static_cast<int>(ax), static_cast<int>(ay),
                  static_cast<int>(bx), static_cast<int>(by), color);
    spr->drawLine(static_cast<int>(ax), static_cast<int>(ay) + 1,
                  static_cast<int>(bx), static_cast<int>(by) + 1, color);
  };

  const uint16_t gold = spr->color565(0xFB, 0xBF, 0x24);

  switch (shownItem()) {
    case PetItem::ITEM_CROWN: {
      // Three-point crown (the app's CROWN_POINTS). The band dips 0.06R
      // below the anchor so it sits on the head.
      const float ux[7] = { -0.24f, -0.27f, -0.13f, 0.0f, 0.13f, 0.27f, 0.24f };
      const float uy[7] = { 0.06f, -0.16f, -0.05f, -0.22f, -0.05f, -0.16f, 0.06f };
      fillArt(ux, uy, 7, gold);
      // band: #d97706 at 45% over the crown fill
      uint16_t accent = blend565(spr.get(), 0xFB, 0xBF, 0x24, 0xD9, 0x77, 0x06, 0.45f);
      strokeArt(-0.22f, 0.0f, 0.22f, 0.0f, accent);
      break;
    }
    case PetItem::ITEM_GLASSES: {
      uint16_t lens = spr->color565(0x14, 0x24, 0x3C);
      fillEllipseArt(-0.22f, 0.0f, 0.18f, 0.14f, lens);   // lens centers rest
      fillEllipseArt(0.22f, 0.0f, 0.18f, 0.14f, lens);    // at ±0.22R
      strokeArt(-0.04f, 0.0f, 0.04f, 0.0f, lens);         // bridge
      break;
    }
    case PetItem::ITEM_BOWTIE: {
      const float ux[6] = { 0.0f, -0.24f, -0.24f, 0.0f, 0.24f, 0.24f };
      const float uy[6] = { -0.06f, -0.14f, 0.14f, 0.06f, 0.14f, -0.14f };
      fillArt(ux, uy, 6, spr->color565(0xF4, 0x3F, 0x5E));
      strokeArt(0.0f, -0.04f, 0.0f, 0.04f, spr->color565(0xBE, 0x12, 0x3C));
      break;
    }
    case PetItem::ITEM_HALO: {
      // ring rx 0.34R / ry 0.07R, stroke 0.04R. One outline that runs around
      // the outside and back around the hole, so the sky shows through.
      for (int i = 0; i < 34; i++) {
        bool outer = i < 17;
        float t = static_cast<float>(outer ? i : 33 - i) / 16.0f * TWO_PI;
        anchorPoint(an, (outer ? 0.34f : 0.28f) * cosf(t),
                    (outer ? 0.09f : 0.045f) * sinf(t), xs[i], ys[i]);
      }
      fillPolyN(xs, ys, 34, gold);
      break;
    }
    case PetItem::ITEM_DIAMOND: {
      const float ux[4] = { 0.0f, 0.16f, 0.0f, -0.16f };
      const float uy[4] = { -0.16f, 0.0f, 0.16f, 0.0f };
      fillArt(ux, uy, 4, spr->color565(0x22, 0xD3, 0xEE));
      // facets: #cffafe at 55% over the diamond fill
      uint16_t facet = blend565(spr.get(), 0x22, 0xD3, 0xEE, 0xCF, 0xFA, 0xFE, 0.55f);
      const float fx[3][3] = { {0.0f, -0.056f, 0.056f}, {-0.16f, -0.056f, 0.0f},
                               {0.16f, 0.056f, 0.0f} };
      const float fy[3][3] = { {-0.16f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.16f},
                               {0.0f, 0.0f, 0.16f} };
      for (int f = 0; f < 3; f++) fillArt(fx[f], fy[f], 3, facet);
      break;
    }
    case PetItem::ITEM_TSHIRT: {
      // Fitted tee: the engine-drawn shirt wraps the body; only the coin
      // emblem rides the torso anchor here.
      fillEllipseArt(0.0f, 0.12f, 0.06f, 0.06f, gold);
      float cxp, cyp, rxp, ryp;
      anchorPoint(an, 0.0f, 0.12f, cxp, cyp);
      anchorPoint(an, 0.033f, 0.12f, rxp, ryp);
      int r = static_cast<int>(hypotf(rxp - cxp, ryp - cyp));
      uint16_t dark = spr->color565(0xD9, 0x77, 0x06);
      spr->drawCircle(static_cast<int>(cxp), static_cast<int>(cyp), r, dark);
      if (r > 1)
        spr->drawCircle(static_cast<int>(cxp), static_cast<int>(cyp), r - 1, dark);
      break;
    }
    default: break;
  }
}

// Fitted tee (composeShirt): the outline is re-computed every frame from the
// live body contour points (dx/dy screen buffer), so it hugs every stage and
// breathes/drifts/reacts with the body.
void FinagotchiPet::drawShirt(float cx, float cy) {
  // Contour point at a screen angle, lerped between the two nearest samples.
  auto ptAt = [&](float deg, float& px, float& py) {
    float t = deg / 360.0f * NRAD;
    float tf = floorf(t);
    int i0 = (static_cast<int>(tf) % NRAD + NRAD) % NRAD;
    int i1 = (i0 + 1) % NRAD;
    float k = t - tf;
    px = lerpf(dx[i0], dx[i1], k);
    py = lerpf(dy[i0], dy[i1], k);
  };
  // Contour point scaled toward (k < 1) or past (k > 1) the body center.
  auto at = [&](float deg, float k, float& px, float& py) {
    float bx, by;
    ptAt(deg, bx, by);
    px = cx + (bx - cx) * k;
    py = cy + (by - cy) * k;
  };

  float xs[15], ys[15];
  for (int i = 0; i < 15; i++)
    at(SHIRT_OUTLINE[i][0], SHIRT_OUTLINE[i][1], xs[i], ys[i]);
  fillPolyN(xs, ys, 15, spr->color565(0x1E, 0x3A, 0x8A));

  // Collar trim: quadratic from at(24,0.87) to at(156,0.87), control pushed
  // down 0.12R, ~2 px with round caps, #93c5fd.
  float c1x, c1y, c2x, c2y;
  at(SHIRT_COLLAR[0][0], SHIRT_COLLAR[0][1], c1x, c1y);
  at(SHIRT_COLLAR[1][0], SHIRT_COLLAR[1][1], c2x, c2y);
  float qx = (c1x + c2x) * 0.5f;
  float qy = fmaxf(c1y, c2y) + 0.12f * R;
  uint16_t trim = spr->color565(0x93, 0xC5, 0xFD);
  const int SEG = 12;
  float px = c1x, py = c1y;
  for (int i = 1; i <= SEG; i++) {
    float t = static_cast<float>(i) / SEG;
    float u = 1.0f - t;
    float x = u * u * c1x + 2.0f * u * t * qx + t * t * c2x;
    float y = u * u * c1y + 2.0f * u * t * qy + t * t * c2y;
    spr->drawLine(static_cast<int>(px), static_cast<int>(py),
                  static_cast<int>(x), static_cast<int>(y), trim);
    spr->drawLine(static_cast<int>(px), static_cast<int>(py) + 1,
                  static_cast<int>(x), static_cast<int>(y) + 1, trim);
    px = x; py = y;
  }
  spr->fillCircle(static_cast<int>(c1x), static_cast<int>(c1y), 1, trim);
  spr->fillCircle(static_cast<int>(c2x), static_cast<int>(c2y), 1, trim);
}

void FinagotchiPet::drawActivity(float nowSec, float cx, float cy) {
  if (activity == AmbientActivity::NONE) return;
  float age = nowSec - activityAt;
  // A nap is the sleepy mood: its Zzz are the life-moment overlay.
  if (activity == AmbientActivity::SLEEP) return;

  int x = static_cast<int>(cx + R * 0.58f);
  int y = static_cast<int>(cy + R * 0.52f + sinf(age * 5.0f) * 2.0f);
  uint16_t shell = spr->color565(0x26, 0x68, 0xB8);
  uint16_t edge = spr->color565(0x9D, 0xCB, 0xFF);
  spr->fillRoundRect(x - 17, y - 9, 34, 18, 5, shell);
  spr->drawRoundRect(x - 17, y - 9, 34, 18, 5, edge);
  spr->drawLine(x - 12, y, x - 5, y, TFT_WHITE);
  spr->drawLine(x - 8, y - 4, x - 8, y + 4, TFT_WHITE);
  spr->drawLine(x - 12, y + 1, x - 5, y + 1, TFT_WHITE);
  spr->drawLine(x - 8, y - 3, x - 8, y + 5, TFT_WHITE);
  spr->fillCircle(x + 6, y - 3, 2, spr->color565(0xF8, 0xB4, 0x3C));
  spr->fillCircle(x + 11, y + 2, 2, spr->color565(0xF3, 0x6F, 0x7C));
  int spark = static_cast<int>(age * 4.0f) % 4;
  spr->fillRect(x - 12 + spark * 7, y - 18, 3, 3,
                spark & 1 ? edge : spr->color565(0x7E, 0xD6, 0xA7));
}

// LevelUpAnimation: sparkle burst on stage-up (700 ms, rises and fades).
void FinagotchiPet::drawBurst(float nowSec, float cx, float cy) {
  float age = nowSec - burstT;
  if (age < 0.0f || age > 0.7f) return;
  float k = age / 0.7f;
  // Square sparks, like the stars on the website. They shrink instead of
  // fading, so they look the same over any sky.
  const uint16_t warm = spr->color565(0xFF, 0xD9, 0x8A);
  const uint16_t white = spr->color565(0xF6, 0xFA, 0xFF);
  float rise = -14.0f * (R / 75.0f) * k;
  float dist = R * (0.5f + 0.45f * easeOutCubic(k));
  for (int i = 0; i < 10; i++) {
    float a = (36.0f * i + 25.0f * k) * DEG_TO_RAD;
    float d = dist * (i & 1 ? 1.0f : 0.82f);
    int size = static_cast<int>((i & 1 ? 8.0f : 5.0f) * (1.0f - k) + 1.0f);
    spr->fillRect(static_cast<int>(cx + cosf(a) * d) - size / 2,
                  static_cast<int>(cy + sinf(a) * d + rise) - size / 2,
                  size, size, i & 1 ? warm : white);
  }
}

void FinagotchiPet::fillHeart(float x, float y, float half, uint16_t color) {
  float xs[16], ys[16];
  for (int i = 0; i < 16; i++) {
    const float t = static_cast<float>(i) / 16.0f * TWO_PI;
    const float s = sinf(t);
    xs[i] = x + half * s * s * s;
    ys[i] = y - half * (13.0f * cosf(t) - 5.0f * cosf(2 * t) - 2.0f * cosf(3 * t) - cosf(4 * t)) / 16.0f;
  }
  fillPolyN(xs, ys, 16, color);
}

// Hearts leave the pet's head one after another, sway upward and shrink away.
void FinagotchiPet::drawHearts(float nowSec, float cx, float cy) {
  const float age = nowSec - pokeT;
  if (age < 0.0f || age > 1.6f) return;
  const int count = 2 + pokeCombo;   // 3 to 7
  const uint16_t pink = spr->color565(0xF3, 0x6F, 0x7C);   // the heart icon's colour
  const uint16_t white = spr->color565(0xF6, 0xFA, 0xFF);
  for (int i = 0; i < count; i++) {
    const float k = (age - 0.08f * i) / 1.0f;
    if (k <= 0.0f || k >= 1.0f) continue;
    // Fan out over the top of the head, alternating sides.
    const float side = (i & 1) ? 1.0f : -1.0f;
    const float lane = 0.18f + 0.14f * static_cast<float>((i + 1) / 2);
    const float x = cx + side * R * lane + sinf(k * 7.0f + i) * R * 0.04f;
    const float y = cy - R * (0.28f + 0.50f * easeOutCubic(k)) + (i % 3) * R * 0.05f;
    const float size = R * (0.075f + 0.02f * (i % 2)) * (k < 0.75f ? 1.0f : (1.0f - k) * 4.0f);
    if (size < 1.5f) continue;
    fillHeart(x, y, size + 2.0f, white);
    fillHeart(x, y, size, pink);
  }
}

// ---------------------------------------------------------------------------

// The part of the shared sky that lies behind the sprite.
void FinagotchiPet::drawBackdrop() {
  const int W = spr->width(), H = spr->height();
  uint16_t* fb = static_cast<uint16_t*>(spr->getPointer());
  const uint16_t* tile = sky::tile();
  for (int y = 0; y < H; y++) {
    const uint16_t* src = tile + ((y + originY) % sky::SIZE) * sky::TILE_W;
    uint16_t* line = fb + y * W;
    for (int x = 0; x < W; x++) line[x] = src[(x + originX) & (sky::TILE_W - 1)];
  }
  sky::eachRect(sky::Scene::STAGE, [](void* ctx, const sky::Rect& r) {
    FinagotchiPet* p = static_cast<FinagotchiPet*>(ctx);
    p->spr->fillRect(r.x - p->originX, r.y - p->originY, r.w, r.h,
                     p->spr->color565(r.rgb >> 16, r.rgb >> 8, r.rgb));
  }, this);
}

// PetCanvas groundShadow on the cloud floor. Mirrors the idle float like the
// app (it tightens and fades as the pet lifts) and shrinks with the reaction
// scale, so a jump reads as airborne.
void FinagotchiPet::drawShadow(float nowSec, float cx, float rScale) {
  float lift = sinf(fmodf(nowSec, 4.0f) / 4.0f * TWO_PI * 0.45f);   // = idle float phase
  float react = clampf(2.0f - rScale, 0.6f, 1.0f);
  float alpha = clampf((0.30f - lift * 0.08f) * react, 0.08f, 0.4f);
  fillEllipse(cx, sky::STAGE_FLOOR - originY - 1.0f, R * 0.46f * (1.0f - lift * 0.12f) * react,
              R * 0.055f * react, spr->color565(0x26, 0x68, 0xB8),
              static_cast<uint8_t>(alpha * 255.0f));
}

// A soap-bubble highlight near the top left of the body. It follows the
// outline, so it sits right on every stage and through morphs and jumps.
void FinagotchiPet::drawShine(const Pose& p, float rotC, float rotS, float scale,
                              float cx, float cy) {
  const uint16_t white = spr->color565(0xFF, 0xFF, 0xFF);
  float xs[14], ys[14];
  for (int i = 0; i < 14; i++) {   // an arc that tapers at both ends
    bool outer = i < 7;
    int k = outer ? i : 13 - i;
    float theta = (208.0f + k * 7.0f) * DEG_TO_RAD;
    float taper = sinf(static_cast<float>(k) / 6.0f * static_cast<float>(PI));
    float r = radiusAt(p.radii, theta) * (outer ? 0.86f : 0.86f - 0.11f * taper);
    mapPoint(cosf(theta) * r, sinf(theta) * r, rotC, rotS, scale, cx, cy, xs[i], ys[i]);
  }
  fillPolyN(xs, ys, 14, white, 120);
  float theta = 262.0f * DEG_TO_RAD, r = radiusAt(p.radii, theta) * 0.81f, x, y;
  mapPoint(cosf(theta) * r, sinf(theta) * r, rotC, rotS, scale, cx, cy, x, y);
  fillEllipse(x, y, R * 0.028f * scale, R * 0.028f * scale, white, 120);
}

// moments.ts overlays, drawn over everything. Positions are in ball-radius
// units around the body center; colors match OVERLAY_* in the app engine.
void FinagotchiPet::drawOverlay(uint8_t kind, float t, float cx, float cy,
                                float eyeX, float eyeY, bool hasEye) {
  const uint16_t white = spr->color565(0xF6, 0xFA, 0xFF);
  auto alpha8 = [](float a) { return static_cast<uint8_t>(clampf(a) * 255.0f); };
  if (kind == OV_DOTS) {
    for (int i = 0; i < 3; i++) {
      float p = bump(fracf(t / 1.2f - i * 0.18f));
      float r = (0.03f + 0.015f * p) * R;
      float xs[16], ys[16];
      for (int k = 0; k < 16; k++) {
        float a = k / 16.0f * TWO_PI;
        xs[k] = cx + (0.36f + i * 0.12f) * R + cosf(a) * r;
        ys[k] = cy + (-0.42f - i * 0.06f) * R + sinf(a) * r;
      }
      fillPolyN(xs, ys, 16, white, alpha8(0.45f + 0.55f * p));
    }
  } else if (kind == OV_ZZZ) {
    for (int i = 0; i < 3; i++) {
      float p = fracf(t / 2.4f + i / 3.0f);
      float x = 0.34f + 0.18f * p, y = -0.36f - 0.26f * p, sz = 0.06f + 0.06f * p;
      float xs[10], ys[10];
      for (int k = 0; k < 10; k++) {
        xs[k] = cx + (x + Z_SHAPE[k][0] * sz) * R;
        ys[k] = cy + (y + Z_SHAPE[k][1] * sz) * R;
      }
      fillPolyN(xs, ys, 10, white, alpha8(bump(p)));
    }
  } else if (kind == OV_SPARKLES) {
    static const float spots[3][3] = {{-0.62f, -0.5f, 0.0f}, {0.66f, -0.36f, 0.33f}, {-0.7f, 0.18f, 0.66f}};
    const uint16_t gold = spr->color565(0xFF, 0xE9, 0xA8);
    for (const auto& s : spots) {
      float p = fracf(t / 1.3f + s[2]);
      float r = 0.09f * bump(p) * R;
      if (r < 0.005f * R) continue;
      float xs[8], ys[8];
      for (int k = 0; k < 8; k++) {
        float a = k / 8.0f * TWO_PI - static_cast<float>(PI) / 2.0f;
        float rr = (k % 2 == 0) ? r : r * 0.32f;
        xs[k] = cx + s[0] * R + cosf(a) * rr;
        ys[k] = cy + s[1] * R + sinf(a) * rr;
      }
      fillPolyN(xs, ys, 8, gold, alpha8(bump(p)));
    }
  } else if (kind == OV_TEAR && hasEye) {
    float p = fracf(t / 2.4f);
    float a = clampf(1.4f - 1.4f * p) * clampf(p * 6.0f);
    float s = 0.05f * R, x = eyeX, y = eyeY + (0.07f + 0.26f * p) * R;
    float xs[12], ys[12];
    xs[0] = x; ys[0] = y - 1.6f * s;
    for (int k = 0; k <= 10; k++) {
      float ang = -0.15f * static_cast<float>(PI) + k / 10.0f * 1.3f * static_cast<float>(PI);
      xs[k + 1] = x + cosf(ang) * s;
      ys[k + 1] = y + sinf(ang) * s;
    }
    fillPolyN(xs, ys, 12, spr->color565(0x8E, 0xC9, 0xFF), alpha8(a));
  }
}

// ---------------------------------------------------------------------------

void FinagotchiPet::render(float nowSec) {
  if (!spr || !spr->created()) return;

  updateActivity(nowSec);
  Pose pose = poseAt(nowSec);

  // look morph (engine.ts lookAtTime, 0.24 s)
  float lk = clampf((nowSec - lookAtT) / 0.24f);
  float le = easeOutQuint(lk);
  float lkYaw = lerpf(lookPrevYaw, lookYaw, le);
  float lkPitch = lerpf(lookPrevPitch, lookPitch, le);
  float lkMix = lerpf(lookPrevMix, lookMix, le);
  float lkWander = lerpf(lookPrevWander, lookWander, le);

  // liveliness (face.ts, exact)
  bool alive = pose.eyeAlpha > 0.01f;
  float wander = alive ? lkWander : 0.0f;
  float dYaw = (loopNoise(nowSec, 11.3f, 0.4f) * 5.5f +
                loopNoise(nowSec, 3.7f, 2.1f) * 1.6f) * wander;
  float dPitch = (loopNoise(nowSec, 9.1f, 1.3f) * 4.2f +
                  loopNoise(nowSec, 4.3f, 0.7f) * 1.3f) * wander;
  float dRoll = loopNoise(nowSec, 13.7f, 3.2f) * 2.2f * wander;
  float driftX = loopNoise(nowSec, 7.9f, 1.9f) * 0.006f;
  float driftY = loopNoise(nowSec, 5.3f, 0.3f) * 0.007f;
  float breath = 1.0f + sinf(nowSec / 3.4f * TWO_PI) * 0.005f;
  float lid = blinkScale(blinkLid(nowSec));   // engine applies blinkScale twice

  // A silly face (poke, meal) takes over from the mood's own performances.
  const PetFace face = faceAt(nowSec);
  if (face != shownFace) {
    wornBefore = shownFace;
    shownFace = face;
    // Chewing swaps faces too fast to hide each one behind a blink.
    if (!(eating(nowSec) && wornBefore != PetFace::NONE)) faceAtT = nowSec;
  }

  // Life moment (moments.ts), blended across a mood change like the faces.
  Life mo = REST_LIFE;
  if (alive && face == PetFace::NONE) {
    PetMoodId from = previewOn ? previewFrom : prevMood;
    float atT = previewOn ? previewAtT : moodAtT;
    mo = lifeAt(shownMood(), nowSec);
    float mk = (nowSec - atT) / 0.45f;
    if (mk < 1.0f) mo = mixLife(lifeAt(from, nowSec), mo, easeOutQuint(clampf(mk)));
  }

  // A poke squashes the body, which wobbles back; the eyes close in a smile
  // unless it is already pulling a face.
  const float poked = nowSec - pokeT;
  if (poked >= 0.0f && poked < 0.7f) {
    const float squash = cosf(poked * 19.0f) * expf(-poked * 6.0f);
    mo.sx *= 1.0f + 0.17f * squash;
    mo.sy *= 1.0f - 0.17f * squash;
    if (face == PetFace::NONE) {
      const float open = lerpf(0.14f, 1.0f, clampf((poked - 0.45f) / 0.25f));
      mo.open[0] *= open;
      mo.open[1] *= open;
    }
  }

  // What it acts out on its own replaces the mood's face for that moment.
  uint8_t mouth = lkMix < 0.5f ? mo.mouth : static_cast<uint8_t>(MOUTH_NONE);
  if (mo.act >= 0 && lkMix < 0.5f) {
    const ExprDef& act = EXPR[mo.act];
    pose.gazeYaw = act.gazeYaw;
    pose.gazePitch = act.gazePitch;
    pose.gazeRoll = act.gazeRoll;
    pose.split = act.split;
    for (int e = 0; e < 2; e++) {
      const Shape& x = act.eyes[e];
      pose.eyes[e] = { x.w, x.h, x.tilt, 1.0f, x.bend, x.cover, x.slant, x.cheek };
    }
  }

  // Every change of face passes through a blink, then opens with a pop. Until
  // the lids meet, the old face is still on.
  float changeLid = 1.0f, pop = 1.0f;
  const float ages[2] = { nowSec - faceAtT, previewOn ? nowSec - previewAtT : nowSec - moodAtT };
  for (float age : ages) {
    if (age < 0.0f || age > 0.55f) continue;
    if (age < 0.18f) changeLid = fminf(changeLid, fabsf(age / 0.09f - 1.0f));
    else pop *= 1.0f + 0.14f * sinf(static_cast<float>(PI) * clampf((age - 0.18f) / 0.3f));
  }
  const PetFace worn = (nowSec - faceAtT < 0.09f) ? wornBefore : face;
  if (worn != PetFace::NONE) {
    const SillyFace& silly = SILLY[static_cast<size_t>(worn)];
    for (int e = 0; e < 2; e++) {
      const Shape& x = silly.eyes[e];
      pose.eyes[e] = { x.w, x.h, x.tilt, 1.0f, x.bend, x.cover, x.slant, x.cheek };
    }
    mouth = silly.mouth;
  }
  mo.eyeScale *= pop;

  float gazeYaw = lerpf(pose.gazeYaw, lkYaw, lkMix) + dYaw + mo.dYaw;
  float gazePitch = lerpf(pose.gazePitch, lkPitch, lkMix) + dPitch + mo.dPitch;
  float gazeRoll = pose.gazeRoll + dRoll + mo.dRoll;

  // A meal: face the food, then bounce with each bite.
  if (eating(nowSec)) {
    const float t = nowSec - eatAtT;
    const float k = clampf(t / 0.25f) * clampf((EAT_SECONDS - t) / 0.4f);
    gazeYaw = lerpf(gazeYaw, 0.0f, k);
    gazePitch = lerpf(gazePitch, t < EAT_BITE ? 16.0f : 4.0f, k);
    gazeRoll = lerpf(gazeRoll, 0.0f, k);
    if (t >= EAT_BITE && t < 2.35f) {
      const float bite = fabsf(sinf((t - EAT_BITE) / 0.34f * static_cast<float>(PI)));
      mo.sx *= 1.0f + 0.05f * bite;
      mo.sy *= 1.0f - 0.05f * bite;
    }
  }

  // reaction keyframes (PetCanvas)
  float rScale = 1.0f, rRot = 0.0f;
  if (reaction != PetReaction::REACT_NONE) {
    const ReactKey* keys = KEYS_JUMP.data();
    size_t nk = KEYS_JUMP.size();
    switch (reaction) {
      case PetReaction::REACT_JUMP:  keys = KEYS_JUMP.data();  nk = KEYS_JUMP.size(); break;
      case PetReaction::REACT_SPIN:  keys = KEYS_SPIN.data();  nk = KEYS_SPIN.size(); break;
      case PetReaction::REACT_GLOW:  keys = KEYS_GLOW.data();  nk = KEYS_GLOW.size(); break;
      case PetReaction::REACT_DANCE: keys = KEYS_DANCE.data(); nk = KEYS_DANCE.size(); break;
      default: break;
    }
    float age = nowSec - reactT;
    if (age >= keys[nk - 1].t) {
      reaction = PetReaction::REACT_NONE;
    } else if (age > 0.0f) {
      size_t seg = 0;
      while (seg < nk - 2 && keys[seg + 1].t < age) seg++;
      float f = easeOutCubic(clampf((age - keys[seg].t) / (keys[seg + 1].t - keys[seg].t)));
      rScale = lerpf(keys[seg].s, keys[seg + 1].s, f);
      rRot = lerpf(keys[seg].r, keys[seg + 1].r, f);
    }
  }

  // idle float (PetCanvas worklet): 4 s loop, ±4 px at R=75
  float idleY = sinf(fmodf(nowSec, 4.0f) / 4.0f * TWO_PI * 0.45f) * -4.0f * (R / 75.0f);

  // Pet floats just above the cloud floor.
  float cx = spr->width() * 0.5f + (pose.offX + driftX) * R;
  // Squash keeps the feet planted: the center drops as the body flattens.
  float plant = (1.0f - mo.sy) * 0.5f;
  float cy = spr->height() * 0.485f + (pose.offY + driftY + mo.hop + plant) * R + idleY;
  float rotC = cosf(rRot * DEG_TO_RAD), rotS = sinf(rRot * DEG_TO_RAD);

  uint16_t bodyColor = spr->color565(static_cast<uint8_t>(pose.fr), static_cast<uint8_t>(pose.fg), static_cast<uint8_t>(pose.fb));

  // Scene: the shared sky, then the shadow on the cloud under the creature
  // (the glow and body draw over both).
  drawBackdrop();
  drawShadow(nowSec, cx, rScale);

  // Soft rim behind the body (PetBody glow). It's mostly white here: a blue or
  // purple pet needs a light edge to stand out from a blue sky.
  for (int i = 0; i < NRAD; i++) {
    float theta = static_cast<float>(i) * (TWO_PI / static_cast<float>(NRAD));
    float r = pose.radii[i] + 0.055f;
    mapPoint(cosf(theta) * r * mo.sx, sinf(theta) * r * breath * mo.sy,
             rotC, rotS, rScale, cx, cy, dx[i], dy[i]);
  }
  float tint = pose.hasGlow ? 0.3f : 0.0f;
  fillPolyN(dx, dy, NRAD, spr->color565(static_cast<uint8_t>(lerpf(0xE6, pose.gr, tint)),
                                        static_cast<uint8_t>(lerpf(0xF1, pose.gg, tint)),
                                        static_cast<uint8_t>(lerpf(0xFF, pose.gb, tint))), 120);

  for (int i = 0; i < NRAD; i++) {
    float theta = static_cast<float>(i) * (TWO_PI / static_cast<float>(NRAD));
    float r = pose.radii[i];
    mapPoint(cosf(theta) * r * mo.sx, sinf(theta) * r * breath * mo.sy,
             rotC, rotS, rScale, cx, cy, dx[i], dy[i]);
  }
  fillPolyN(dx, dy, NRAD, bodyColor);
  drawShine(pose, rotC, rotS, rScale, cx, cy);

  // Fitted tee wraps the live body contour; drawn before the eyes.
  // Z-order: body -> shirt -> collar -> eyes -> anchored accessory.
  if (shownItem() == PetItem::ITEM_TSHIRT) drawShirt(cx, cy);

  float eyeX[2] = {0.0f, 0.0f}, eyeY[2] = {0.0f, 0.0f};
  bool eyesOk = false;
  if (alive) {
    EyePose ep[2];
    eyePoses(gazeYaw, gazePitch, gazeRoll, R, pose.split, ep);
    eyesOk = ep[0].depth > 0.02f && ep[1].depth > 0.02f;
    for (int i = 0; i < 2; i++) {
      // Same screen position math as drawEye — the face anchor rides these.
      float fit = radiusAt(pose.radii, atan2f(ep[i].y, ep[i].x));
      float tx = cx + ep[i].x * fit * mo.sx, ty = cy + ep[i].y * fit * mo.sy;
      eyeX[i] = cx + (tx - cx) * rotC - (ty - cy) * rotS;
      eyeY[i] = cy + (tx - cx) * rotS + (ty - cy) * rotC;
      drawEye(pose, ep[i], pose.eyes[i], fminf(lid, blinkScale(changeLid)), rotC, rotS, rScale,
              cx, cy, bodyColor, mo.sx, mo.sy, mo.eyeScale, mo.open[i]);
    }
  }

  // The mouth hangs under the eyes, turned and scaled with them.
  if (eyesOk) {
    const float tilt = atan2f(eyeY[1] - eyeY[0], eyeX[1] - eyeX[0]);
    const float sep = hypotf(eyeX[1] - eyeX[0], eyeY[1] - eyeY[0]) * 0.5f;
    const float fit = clampf(sep / (GLASSES_REST_HALF_SEP * R), 0.7f, 1.2f) * rScale;
    Anchor an = { fit * cosf(tilt), fit * sinf(tilt), -fit * sinf(tilt), fit * cosf(tilt),
                  (eyeX[0] + eyeX[1]) * 0.5f, (eyeY[0] + eyeY[1]) * 0.5f };
    float mx, my;
    anchorPoint(an, 0.0f, 0.25f, mx, my);
    mouthX = static_cast<int>(mx);
    mouthY = static_cast<int>(my);
    drawMouth(mouth, an);
  }

  if (shownItem() != PetItem::ITEM_NONE) {
    Anchor an;
    if (anchorFor(pose, eyeX, eyeY, eyesOk, gazeRoll, breath,
                  rotC, rotS, rRot, rScale, cx, cy, an)) {
      drawItem(an);
    }
  }
  drawOverlay(mo.overlay, nowSec, cx, cy, eyeX[0], eyeY[0], eyesOk);
  drawActivity(nowSec, cx, cy);
  drawBurst(nowSec, cx, cy);
  drawHearts(nowSec, cx, cy);
  // No pushSprite: the sprite holds ONLY the pet scene. The LVGL UI layer
  // binds this framebuffer to a canvas and its flush owns the panel.
}
