/*
  boot_screen.cpp — see boot_screen.h.
*/

#include "boot_screen.h"
#include <Arduino.h>
#include <lvgl.h>
#include "sky.h"

LV_FONT_DECLARE(dm_sans_12)
LV_FONT_DECLARE(dm_sans_14)
LV_FONT_DECLARE(dm_sans_16)
LV_FONT_DECLARE(dm_sans_28)

namespace {

constexpr int W = sky::SIZE;
constexpr int STRIP = 8;
constexpr uint32_t TEXT = 0xF6FAFF, INK = 0x0B2858, INK_MUTED = 0x46648F;
constexpr uint32_t ACCENT = 0x8DC9F6, REWARD = 0xFFD98A, DANGER = 0xB3283A;
constexpr uint32_t NAVY = 0x0B2858, SKY = 0x8EBCF3, TAGLINE = 0xE0EBF8;

constexpr int SYMBOL = 112;                 // the symbol's box, in px
constexpr int SYMBOL_CX = 120, SYMBOL_CY = 89;
constexpr int WORD_Y = 147;
constexpr int TAG_Y = 186, TAG_LINE = 15;   // two lines; status() reuses them

uint16_t to565(uint32_t c) { return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F); }
uint16_t swap16(uint16_t c) { return static_cast<uint16_t>((c >> 8) | (c << 8)); }

// A few rows of the screen, in panel byte order.
struct Strip {
  uint16_t* px;
  int y0, y1;

  bool has(int x, int y) const { return x >= 0 && x < W && y >= y0 && y < y1; }

  void set(int x, int y, uint32_t rgb, uint8_t alpha) {
    if (!has(x, y) || !alpha) return;
    uint16_t& p = px[(y - y0) * W + x];
    uint16_t c = to565(rgb);
    if (alpha < 255) {
      uint16_t b = swap16(p);
      int r = (b >> 11) + (((c >> 11) - (b >> 11)) * alpha) / 255;
      int g = ((b >> 5) & 63) + ((((c >> 5) & 63) - ((b >> 5) & 63)) * alpha) / 255;
      int l = (b & 31) + (((c & 31) - (b & 31)) * alpha) / 255;
      c = static_cast<uint16_t>((r << 11) | (g << 5) | l);
    }
    p = swap16(c);
  }
};

void skyRect(void* ctx, const sky::Rect& r) {
  Strip& s = *static_cast<Strip*>(ctx);
  for (int y = max<int>(r.y, s.y0); y < min<int>(r.y + r.h, s.y1); y++)
    for (int x = max<int>(r.x, 0); x < min<int>(r.x + r.w, W); x++) s.set(x, y, r.rgb, 255);
}

void background(Strip& s) {
  const uint16_t* tile = sky::tile();
  for (int y = s.y0; y < s.y1; y++)
    for (int x = 0; x < W; x++) s.px[(y - s.y0) * W + x] = tile[y * sky::TILE_W + x % sky::TILE_W];
  sky::eachRect(sky::Scene::STAGE, skyRect, &s);
}

int textWidth(const lv_font_t& font, const char* text) {
  int w = 0;
  for (; *text; text++) w += lv_font_get_glyph_width(&font, static_cast<uint8_t>(*text),
                                                     static_cast<uint8_t>(text[1]));
  return w;
}

// Plain ASCII from the interface's 4-bit fonts.
void glyphs(Strip& s, const lv_font_t& font, const char* text, int x, int y, uint32_t rgb,
            int alpha = 255) {
  if (alpha <= 0 || y + font.line_height <= s.y0 || y >= s.y1) return;
  const lv_font_fmt_txt_dsc_t* d = static_cast<const lv_font_fmt_txt_dsc_t*>(font.dsc);
  for (; *text; text++) {
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(&font, &g, static_cast<uint8_t>(*text),
                               static_cast<uint8_t>(text[1])) || g.resolved_font != &font) continue;
    const uint8_t* bits = d->glyph_bitmap + d->glyph_dsc[g.gid.index].bitmap_index;
    int top = y + font.line_height - font.base_line - g.box_h - g.ofs_y;
    for (int j = 0, i = 0; j < g.box_h; j++)
      for (int k = 0; k < g.box_w; k++, i++) {
        uint8_t v = i & 1 ? bits[i >> 1] & 15 : bits[i >> 1] >> 4;
        s.set(x + g.ofs_x + k, top + j, rgb, v * 17 * alpha / 255);
      }
    x += g.adv_w;
  }
}

void centered(Strip& s, const lv_font_t& font, const char* text, int y, uint32_t rgb,
              int alpha = 255) {
  glyphs(s, font, text, (W - textWidth(font, text)) / 2, y, rgb, alpha);
}

// --- the brand symbol ---------------------------------------------------------
// The brand kit's blob (finagotchi-icon.svg) in a 48.6-unit box: a soft fill,
// its outline, and the dot. Fill and outline are rasterized once into an alpha
// mask, so each animation frame only scales it, in integers (the C5 has no FPU).

constexpr float BOX = 48.6f, BOX_X = 1.03f, BOX_Y = 0.8f;
constexpr float DOT_X = 24.0f, DOT_Y = 27.0f, DOT_R = 7.8f;

struct Curve { float x1, y1, x2, y2, x, y; };
const Curve OUTLINE[] = {   // cubic segments, starting at 24,5
  { 32, 5, 31, 15, 36, 17 }, { 41, 19, 48, 19, 46, 27 }, { 44, 35, 36, 34, 35, 40 },
  { 34, 46, 25, 47, 21, 42 }, { 17, 37, 11, 45, 6, 39 }, { 1, 33, 9, 28, 6, 22 },
  { 3, 16, 4, 14, 12, 14 }, { 20, 14, 17, 5, 24, 5 },
};
constexpr int CURVE_STEPS = 10;
constexpr int POINTS = (sizeof(OUTLINE) / sizeof(OUTLINE[0])) * CURVE_STEPS;

void symbolMask(uint8_t* mask) {
  float xs[POINTS], ys[POINTS];
  const float k = SYMBOL / BOX;
  float px = 24, py = 5;
  int n = 0;
  for (const Curve& c : OUTLINE) {
    for (int i = 1; i <= CURVE_STEPS; i++) {
      float t = i / static_cast<float>(CURVE_STEPS), u = 1 - t;
      float x = u * u * u * px + 3 * u * u * t * c.x1 + 3 * u * t * t * c.x2 + t * t * t * c.x;
      float y = u * u * u * py + 3 * u * u * t * c.y1 + 3 * u * t * t * c.y2 + t * t * t * c.y;
      xs[n] = (x - BOX_X) * k;
      ys[n] = (y - BOX_Y) * k;
      n++;
    }
    px = c.x;
    py = c.y;
  }

  // Fill at 16%: even-odd over four sub-rows per pixel row.
  memset(mask, 0, SYMBOL * SYMBOL);
  for (int y = 0; y < SYMBOL; y++) {
    uint8_t cover[SYMBOL] = {};
    for (int sub = 0; sub < 4; sub++) {
      float sy = y + (sub + 0.5f) / 4;
      float cross[8];
      int hits = 0;
      for (int i = 0, j = n - 1; i < n; j = i++) {
        if ((ys[i] > sy) == (ys[j] > sy) || hits == 8) continue;
        float x = xs[i] + (sy - ys[i]) * (xs[j] - xs[i]) / (ys[j] - ys[i]);
        int at = hits++;
        while (at > 0 && cross[at - 1] > x) { cross[at] = cross[at - 1]; at--; }
        cross[at] = x;
      }
      for (int h = 0; h + 1 < hits; h += 2)
        for (int x = max(0, static_cast<int>(cross[h] + 0.5f));
             x < min(SYMBOL, static_cast<int>(cross[h + 1] + 0.5f)); x++) cover[x] += 10;
    }
    for (int x = 0; x < SYMBOL; x++) mask[y * SYMBOL + x] = cover[x];   // 40 = 16%
  }

  // The outline on top, 1.7 units wide with round joins.
  const float half = 1.7f * k / 2;
  for (int i = 0, j = n - 1; i < n; j = i++) {
    float ax = xs[j], ay = ys[j], bx = xs[i] - ax, by = ys[i] - ay;
    float len = bx * bx + by * by;
    int x0 = max(0, static_cast<int>(min(ax, xs[i]) - half - 1));
    int x1 = min(SYMBOL - 1, static_cast<int>(max(ax, xs[i]) + half + 1));
    int y0 = max(0, static_cast<int>(min(ay, ys[i]) - half - 1));
    int y1 = min(SYMBOL - 1, static_cast<int>(max(ay, ys[i]) + half + 1));
    for (int y = y0; y <= y1; y++)
      for (int x = x0; x <= x1; x++) {
        float qx = x + 0.5f - ax, qy = y + 0.5f - ay;
        float t = len > 0 ? constrain((qx * bx + qy * by) / len, 0.0f, 1.0f) : 0.0f;
        float d = sqrtf((qx - t * bx) * (qx - t * bx) + (qy - t * by) * (qy - t * by));
        float a = constrain(half + 0.5f - d, 0.0f, 1.0f);
        uint8_t v = static_cast<uint8_t>(a * 255);
        if (v > mask[y * SYMBOL + x]) mask[y * SYMBOL + x] = v;
      }
  }
}

// One frame of the splash.
struct Pose {
  float wide = 1, tall = 1;     // the jelly squash of the symbol
  float blink = 1;              // the dot's height
  int ring = 0, ringAlpha = 0;  // radius of the pulse
  int wordDrop = 0, wordAlpha = 255;
  int dotDrop = 0;              // the wordmark's period
  bool period = true;
  int tagAlpha = 255;
};

void symbol(Strip& s, const uint8_t* mask, const Pose& p) {
  const int halfW = static_cast<int>(SYMBOL / 2 * p.wide), halfH = static_cast<int>(SYMBOL / 2 * p.tall);
  if (halfW < 2 || halfH < 2) return;
  const int32_t stepX = static_cast<int32_t>(65536 / p.wide), stepY = static_cast<int32_t>(65536 / p.tall);
  const int32_t mid = (SYMBOL << 15) - 32768;   // mask center, 16.16
  for (int y = max(s.y0, SYMBOL_CY - halfH); y < min(s.y1, SYMBOL_CY + halfH); y++) {
    int32_t v = mid + (y - SYMBOL_CY) * stepY + stepY / 2;
    if (v < 0 || v >= (SYMBOL - 1) << 16) continue;
    const uint8_t* row = mask + (v >> 16) * SYMBOL;
    int fy = (v >> 8) & 255;
    for (int x = max(0, SYMBOL_CX - halfW); x < min(W, SYMBOL_CX + halfW); x++) {
      int32_t u = mid + (x - SYMBOL_CX) * stepX + stepX / 2;
      if (u < 0 || u >= (SYMBOL - 1) << 16) continue;
      const uint8_t* m = row + (u >> 16);
      int fx = (u >> 8) & 255;
      int top = m[0] * (256 - fx) + m[1] * fx;
      int bottom = m[SYMBOL] * (256 - fx) + m[SYMBOL + 1] * fx;
      int a = (top * (256 - fy) + bottom * fy) >> 16;
      if (a) s.set(x, y, SKY, static_cast<uint8_t>(a));
    }
  }

  // The dot, squashed with the body; it blinks by flattening.
  const float k = SYMBOL / BOX;
  const float cx = SYMBOL_CX + ((DOT_X - BOX_X) * k - SYMBOL / 2) * p.wide;
  const float cy = SYMBOL_CY + ((DOT_Y - BOX_Y) * k - SYMBOL / 2) * p.tall;
  const float rx = DOT_R * k * p.wide, ry = DOT_R * k * p.tall * p.blink;
  if (rx < 1 || ry < 1) return;
  for (int y = max(s.y0, static_cast<int>(cy - ry)); y < min(s.y1, static_cast<int>(cy + ry) + 2); y++)
    for (int x = static_cast<int>(cx - rx); x <= static_cast<int>(cx + rx) + 1; x++) {
      float dx = (x + 0.5f - cx) / rx, dy = (y + 0.5f - cy) / ry;
      float edge = (1.0f - sqrtf(dx * dx + dy * dy)) * min(rx, ry) + 0.5f;
      if (edge > 0) s.set(x, y, SKY, static_cast<uint8_t>(min(edge, 1.0f) * 217));   // 85%
    }
}

// A 2 px ring spreading out from the symbol, in integers.
void ring(Strip& s, int r, int alpha) {
  if (r <= 0 || alpha <= 0) return;
  const int band = 3 * r;   // |d*d - r*r| for about 1.5 px either side
  for (int y = max(s.y0, SYMBOL_CY - r - 2); y < min(s.y1, SYMBOL_CY + r + 3); y++) {
    const int dy = y - SYMBOL_CY;
    for (int x = max(0, SYMBOL_CX - r - 2); x < min(W, SYMBOL_CX + r + 3); x++) {
      const int dx = x - SYMBOL_CX;
      const int e = abs(dx * dx + dy * dy - r * r);
      if (e < band) s.set(x, y, SKY, static_cast<uint8_t>(alpha * (band - e) / band));
    }
  }
}

float phase(uint32_t t, uint32_t from, uint32_t ms) {
  return t <= from ? 0.0f : min(1.0f, (t - from) / static_cast<float>(ms));
}
float smooth(float k) { return k * k * (3 - 2 * k); }
float backOut(float k) { float u = k - 1; return 1 + 2.6f * u * u * u + 1.6f * u * u; }

// The app's splash, on the round screen: the symbol lands like jelly, a ring
// spreads, the wordmark rises, the dot blinks and the period drops in.
Pose poseAt(uint32_t t) {
  static const struct { uint16_t t; float wide, tall; } JELLY[] = {
    { 0, 0.2f, 0.2f }, { 220, 1.16f, 0.86f }, { 360, 0.9f, 1.12f }, { 480, 1.06f, 0.95f }, { 640, 1, 1 },
  };
  Pose p;
  for (int i = 1; i < 5; i++) {
    if (t >= JELLY[i].t) continue;
    float k = smooth((t - JELLY[i - 1].t) / static_cast<float>(JELLY[i].t - JELLY[i - 1].t));
    p.wide = JELLY[i - 1].wide + (JELLY[i].wide - JELLY[i - 1].wide) * k;
    p.tall = JELLY[i - 1].tall + (JELLY[i].tall - JELLY[i - 1].tall) * k;
    break;
  }
  float r = phase(t, 220, 700);
  if (r > 0 && r < 1) {
    float out = 1 - (1 - r) * (1 - r) * (1 - r);
    p.ring = static_cast<int>(SYMBOL / 2 * (0.8f + out));
    p.ringAlpha = static_cast<int>(150 * (1 - out));
  }
  p.blink = 1 - 0.88f * (phase(t, 720, 90) - phase(t, 810, 110));
  float w = phase(t, 340, 420);
  p.wordDrop = static_cast<int>(lroundf(18 * (1 - backOut(w))));
  p.wordAlpha = static_cast<int>(255 * w);
  p.period = t >= 700;
  p.dotDrop = static_cast<int>(lroundf(-14 * (1 - backOut(phase(t, 700, 300)))));
  p.tagAlpha = static_cast<int>(255 * phase(t, 760, 360));
  return p;
}

void wordmark(Strip& s, const Pose& p) {
  const int x = (W - textWidth(dm_sans_28, "finagotchi.")) / 2;
  glyphs(s, dm_sans_28, "finagotchi", x, WORD_Y + p.wordDrop, TEXT, p.wordAlpha);
  if (p.period)
    glyphs(s, dm_sans_28, ".", x + textWidth(dm_sans_28, "finagotchi"), WORD_Y + p.dotDrop, SKY);
}

void pill(Strip& s, int x, int y, int w, int h, uint32_t rgb) {
  const float r = h / 2.0f;
  for (int j = max(s.y0, y); j < min(s.y1, y + h); j++)
    for (int i = x; i < x + w; i++) {
      float px = i + 0.5f, py = j + 0.5f - (y + r);
      float cx = constrain(px, x + r, x + w - r);
      float edge = r + 0.5f - sqrtf((px - cx) * (px - cx) + py * py);
      s.set(i, j, rgb, static_cast<uint8_t>(constrain(edge, 0.0f, 1.0f) * 255));
    }
}

void navy(Strip& s) {
  const uint16_t c = swap16(to565(NAVY));
  for (int i = 0; i < (s.y1 - s.y0) * W; i++) s.px[i] = c;
}

template <typename Paint>
void compose(TFT_eSPI& tft, int from, int to, Paint paint, void (*under)(Strip&) = background) {
  from = max(from, 0);
  to = min(to, W);
  uint16_t* buf = static_cast<uint16_t*>(malloc(W * STRIP * sizeof(uint16_t)));
  if (!buf) return;   // the picture stays as it was; booting goes on
  tft.setSwapBytes(false);
  for (int y = from; y < to; y += STRIP) {
    Strip s = { buf, y, min(y + STRIP, to) };
    under(s);
    paint(s);
    tft.pushImage(0, y, W, s.y1 - s.y0, buf);
  }
  free(buf);
}

} // namespace

void bootscreen::splash(TFT_eSPI& tft, uint32_t durationMs) {
  constexpr uint32_t ANIM_MS = 1150;
  uint8_t* mask = static_cast<uint8_t*>(malloc(SYMBOL * SYMBOL));   // 12.5 KB, freed below
  if (mask) symbolMask(mask);

  Pose p;
  auto paint = [&](Strip& s) {
    if (mask) symbol(s, mask, p);
    ring(s, p.ring, p.ringAlpha);
    wordmark(s, p);
    centered(s, dm_sans_12, "Better financial habits", TAG_Y, TAGLINE, p.tagAlpha);
    centered(s, dm_sans_12, "within reach.", TAG_Y + TAG_LINE, TAGLINE, p.tagAlpha);
  };

  p = poseAt(0);
  compose(tft, 0, W, paint, navy);
  const uint32_t started = millis();
  for (uint32_t t = 0; t < ANIM_MS; t = millis() - started) {
    p = poseAt(t);
    compose(tft, 0, 224, paint, navy);
    delay(2);
  }
  p = Pose();                       // settle exactly on the last frame
  compose(tft, 0, 224, paint, navy);
  free(mask);
  const uint32_t spent = millis() - started;
  if (spent < durationMs) delay(durationMs - spent);
}

void bootscreen::status(TFT_eSPI& tft, const char* msg) {
  compose(tft, TAG_Y, TAG_Y + 2 * TAG_LINE + 4, [&](Strip& s) {
    centered(s, dm_sans_12, msg, TAG_Y + 4, TAGLINE);
  }, navy);
}

void bootscreen::update(TFT_eSPI& tft, const Update& u, bool everything) {
  constexpr int BAR_X = 34, BAR_Y = 128, BAR_W = W - 2 * BAR_X, BAR_H = 24, PAD = 4;
  auto paint = [&](Strip& s) {
    centered(s, dm_sans_28, "Updating", 32, TEXT);
    centered(s, dm_sans_16, u.subtitle, 68, TEXT);
    pill(s, BAR_X, BAR_Y, BAR_W, BAR_H, TEXT);
    pill(s, BAR_X + PAD, BAR_Y + PAD, BAR_W - 2 * PAD, BAR_H - 2 * PAD, ACCENT);
    int fill = (BAR_W - 2 * PAD) * u.pct / 100;
    if (u.pct > 0) pill(s, BAR_X + PAD, BAR_Y + PAD, max(fill, BAR_H - 2 * PAD), BAR_H - 2 * PAD, REWARD);
    centered(s, dm_sans_16, u.line1, 178, u.error ? DANGER : INK);
    centered(s, dm_sans_14, u.line2, 200, INK_MUTED);
  };
  if (everything) { compose(tft, 0, W, paint); return; }
  compose(tft, BAR_Y, BAR_Y + BAR_H, paint);
  compose(tft, 176, 222, paint);
}
