#include "sky.h"

#include <stddef.h>

namespace {

// The app's five-stop skies (src/theme/skies.ts), at its stops
// (gradientStops.landing). softCloud is the app's far cloud on that sky.
constexpr int STOPS = 5;
const uint8_t STOP_AT[STOPS] = { 0, 30, 55, 83, 100 };   // percent of the height
struct Theme { uint32_t stop[STOPS]; uint32_t softCloud; };

// Order matches SCENE_THEMES in pet.cpp.
const Theme THEMES[] = {
  { { 0x163F82, 0x2E72C4, 0x22569F, 0x153974, 0x112F62 }, 0x498AD2 },   // default
  { { 0x0A2A4A, 0x0E4A60, 0x1B8688, 0x7FD3C1, 0xCDEFE3 }, 0x4D7989 },   // aurora
  { { 0x2B1F5E, 0x683A7D, 0xCF6079, 0xF5A57D, 0xFBDDBB }, 0x8F6D9F },   // sunset
  { { 0x060B1C, 0x0A1533, 0x11224A, 0x1B3462, 0x28477B }, 0x4A5268 },   // midnight
  { { 0x130B35, 0x2B1763, 0x5931A4, 0x9A7BDE, 0xD9CDF6 }, 0x62538C },   // galaxy
  { { 0x3B2507, 0x754A0E, 0xC2831C, 0xF0C158, 0xFBE8B5 }, 0x99794D },   // gold
};
constexpr uint8_t THEME_COUNT = sizeof(THEMES) / sizeof(THEMES[0]);

uint8_t curTheme = 0xFF;
uint16_t tileData[sky::TILE_W * sky::SIZE];
uint32_t shift = 0;

// Cloud shapes from the website's PixelSky. Bit 15 is the leftmost block.
struct Shape { uint8_t w, h; const uint16_t* rows; };
const uint16_t SHAPE_A[] = { 0x0780, 0x1FE0, 0x3FF6, 0x7FFF, 0xFFFF, 0x7FFE };
const uint16_t SHAPE_B[] = { 0x0380, 0x2FC0, 0x7FE0, 0xFFF0, 0x7FC0 };
const Shape SHAPES[] = { { 16, 6, SHAPE_A }, { 12, 5, SHAPE_B } };

struct Cloud { int16_t x, y; uint8_t shape, block; bool bright; };
const Cloud STAGE_CLOUDS[] = {
  { 196, 66, 1, 3, false }, { 70, 50, 1, 3, false }, { 8, 96, 0, 4, true }, { 172, 112, 1, 4, true },
};
const Cloud LIST_CLOUDS[] = {   // low, so headers stay on plain sky
  { 150, 84, 0, 4, false }, { 6, 66, 1, 5, false }, { 60, 150, 0, 4, false },
};

struct Star { uint8_t x, y, size; };
const Star STARS[] = {   // clear of the bezel dots and the header text
  { 66, 72, 3 }, { 30, 76, 2 }, { 18, 92, 3 }, { 46, 134, 2 }, { 210, 74, 3 },
  { 168, 74, 2 }, { 226, 104, 2 }, { 200, 146, 2 }, { 36, 152, 3 },
};

// The cloud floor's edge: round puffs, drawn in blocks like the clouds. A
// shaded row of puffs peeks out between the white ones.
struct Puff { int16_t x; uint8_t r, rise; };   // rise: top above the floor line
const Puff FRONT[] = {
  { 2, 20, 16 }, { 38, 19, 12 }, { 76, 22, 16 }, { 120, 26, 12 }, { 164, 22, 16 },
  { 202, 19, 12 }, { 238, 20, 16 },
};
const Puff BACK[] = { { 22, 17, 22 }, { 56, 15, 20 }, { 184, 15, 20 }, { 218, 17, 22 } };
constexpr int BLOCK = 4;
constexpr int COLS = sky::SIZE / BLOCK;

uint8_t channel(uint32_t rgb, int s) { return static_cast<uint8_t>(rgb >> s); }

// Clouds leave on one side and return on the other.
int cloudX(const Cloud& c, uint32_t s) {
  uint32_t width = SHAPES[c.shape].w * c.block;
  uint32_t moved = (c.x + width + s / (c.bright ? 1 : 2)) % (sky::SIZE + width);
  return static_cast<int>(moved) - static_cast<int>(width);
}

const Cloud* clouds(sky::Scene scene, size_t& n) {
  if (scene == sky::Scene::STAGE) { n = sizeof(STAGE_CLOUDS) / sizeof(Cloud); return STAGE_CLOUDS; }
  n = sizeof(LIST_CLOUDS) / sizeof(Cloud);
  return LIST_CLOUDS;
}

void emit(sky::RectFn fn, void* ctx, int x, int y, int w, int h, uint32_t rgb) {
  fn(ctx, { static_cast<int16_t>(x), static_cast<int16_t>(y),
            static_cast<int16_t>(w), static_cast<int16_t>(h), rgb });
}

// Height of a row of puffs over one block column, in blocks.
template <size_t N>
int puffHeight(const Puff (&puffs)[N], int col) {
  int x = col * BLOCK + BLOCK / 2, best = 0;
  for (const Puff& p : puffs) {
    int dx = x - p.x, y = p.rise;
    if (dx < 0) dx = -dx;
    while (y > 0 && dx * dx + (p.r - p.rise + y) * (p.r - p.rise + y) > p.r * p.r) y--;
    if (dx < p.r && y > best) best = y;
  }
  int blocks = (best + BLOCK / 2) / BLOCK;
  return blocks ? blocks : 1;
}

template <size_t N>
void drawPuffs(const Puff (&puffs)[N], int floorY, uint32_t rgb, sky::RectFn fn, void* ctx) {
  static uint8_t heights[COLS];   // one set per N: FRONT and BACK differ in size
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < COLS; i++) heights[i] = static_cast<uint8_t>(puffHeight(puffs, i));
    ready = true;
  }
  for (int i = 0; i < COLS;) {
    int start = i, h = heights[i];
    while (i < COLS && heights[i] == h) i++;
    if (h) emit(fn, ctx, start * BLOCK, floorY - h * BLOCK, (i - start) * BLOCK, h * BLOCK, rgb);
  }
}

void drawCloud(const Cloud& c, uint32_t soft, sky::RectFn fn, void* ctx) {
  const Shape& s = SHAPES[c.shape];
  int x0 = cloudX(c, shift);
  for (int row = 0; row < s.h; row++) {
    uint32_t rgb = !c.bright ? soft : (row == s.h - 1 ? sky::CLOUD_SHADE : sky::CLOUD);
    for (int col = 0; col < s.w;) {
      if (!(s.rows[row] & (0x8000 >> col))) { col++; continue; }
      int start = col;
      while (col < s.w && (s.rows[row] & (0x8000 >> col))) col++;
      emit(fn, ctx, x0 + start * c.block, c.y + row * c.block,
           (col - start) * c.block, c.block, rgb);
    }
  }
}

} // namespace

void sky::setTheme(uint8_t id) {
  if (id >= THEME_COUNT) id = 0;
  if (id == curTheme) return;
  curTheme = id;
  const Theme& t = THEMES[id];
  // RGB565 alone would show wide bands across 240 rows, so dither 8x8.
  for (int y = 0; y < SIZE; y++) {
    int at = y * 10000 / SIZE, seg = 0;        // hundredths of a percent
    while (seg < STOPS - 2 && at >= STOP_AT[seg + 1] * 100) seg++;
    uint32_t a = t.stop[seg], b = t.stop[seg + 1];
    int k = (at - STOP_AT[seg] * 100) * 256 / ((STOP_AT[seg + 1] - STOP_AT[seg]) * 100);
    int rgb[3];
    for (int i = 0; i < 3; i++) {
      int from = channel(a, 16 - i * 8), to = channel(b, 16 - i * 8);
      rgb[i] = from * 256 + (to - from) * k;   // 8.8
    }
    for (int x = 0; x < TILE_W; x++) {
      int bx = x, by = y & 7, m = 0;
      for (int bit = 0; bit < 3; bit++) {      // Bayer threshold, 0..63
        m = (m << 2) | ((((bx ^ by) & 1) << 1) | (by & 1));
        bx >>= 1; by >>= 1;
      }
      int r = (rgb[0] + m * 32) >> 11, g = (rgb[1] + m * 16) >> 10, bl = (rgb[2] + m * 32) >> 11;
      if (r > 31) r = 31;
      if (g > 63) g = 63;
      if (bl > 31) bl = 31;
      uint16_t v = static_cast<uint16_t>(r << 11 | g << 5 | bl);
      tileData[y * TILE_W + x] = static_cast<uint16_t>(v << 8 | v >> 8);
    }
  }
}

const uint16_t* sky::tile() {
  if (curTheme >= THEME_COUNT) setTheme(0);
  return tileData;
}

void sky::eachRect(Scene scene, RectFn fn, void* ctx) {
  uint32_t soft = THEMES[curTheme < THEME_COUNT ? curTheme : 0].softCloud;
  for (const Star& s : STARS) emit(fn, ctx, s.x, s.y, s.size, s.size, s.size > 2 ? 0xCFE6FF : 0x8FB4E0);
  size_t n;
  const Cloud* c = clouds(scene, n);
  for (size_t i = 0; i < n; i++) drawCloud(c[i], soft, fn, ctx);

  int floorY = scene == Scene::STAGE ? STAGE_FLOOR : LIST_FLOOR;
  drawPuffs(BACK, floorY, CLOUD_SHADE, fn, ctx);
  drawPuffs(FRONT, floorY, CLOUD, fn, ctx);
  emit(fn, ctx, 0, floorY, SIZE, SIZE - floorY, CLOUD);
}

void sky::drift(Scene scene, RectFn changed, void* ctx) {
  size_t n;
  const Cloud* c = clouds(scene, n);
  uint32_t next = shift + 1;
  for (size_t i = 0; i < n; i++) {
    int from = cloudX(c[i], shift), to = cloudX(c[i], next);
    if (from == to) continue;
    const Shape& s = SHAPES[c[i].shape];
    if (to < from) {   // wrapped: clear the old place, draw the new one
      emit(changed, ctx, from, c[i].y, s.w * c[i].block, s.h * c[i].block, 0);
      from = to;
    }
    emit(changed, ctx, from, c[i].y, s.w * c[i].block + 1, s.h * c[i].block, 0);
  }
  shift = next;
}
