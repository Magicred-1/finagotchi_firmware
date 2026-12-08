#include "sky.h"

#include <stddef.h>

namespace {

struct Theme { uint32_t top, middle, bottom, softCloud; };

// Order matches SCENE_THEMES in pet.cpp. Every sky stays dark enough for
// white text; the first one is the landing page's.
const Theme THEMES[] = {
  { 0x0B2858, 0x174A8C, 0x2F74C4, 0x2A63AB },   // default
  { 0x0B2858, 0x12546F, 0x1F8A86, 0x1F6E80 },   // aurora
  { 0x2A1F55, 0x7A3A6B, 0xC2605F, 0x8F4A70 },   // sunset
  { 0x060E1C, 0x0B2142, 0x153A6B, 0x17386A },   // midnight
  { 0x1A1147, 0x3D2A86, 0x6B4BB8, 0x523A9C },   // galaxy
  { 0x3A2A1C, 0x7A5520, 0xA87828, 0x8A6228 },   // gold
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
    bool upper = y < SIZE / 2;
    uint32_t a = upper ? t.top : t.middle, b = upper ? t.middle : t.bottom;
    int k = (upper ? y : y - SIZE / 2) * 256 / (SIZE / 2);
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
