/*
  boot_screen.cpp — see boot_screen.h.
*/

#include "boot_screen.h"
#include <Arduino.h>
#include <lvgl.h>
#include "logo.h"
#include "sky.h"

LV_FONT_DECLARE(dm_sans_12)
LV_FONT_DECLARE(dm_sans_14)
LV_FONT_DECLARE(dm_sans_16)
LV_FONT_DECLARE(dm_sans_28)

namespace {

constexpr int W = sky::SIZE;
constexpr int STRIP = 8;
constexpr uint16_t LOGO_KEY = 0x094B;          // the logo's navy background
constexpr uint32_t TEXT = 0xF6FAFF, INK = 0x0B2858, INK_MUTED = 0x46648F;
constexpr uint32_t ACCENT = 0x8DC9F6, REWARD = 0xFFD98A, DANGER = 0xB3283A;

constexpr int LOGO_Y = 46;
constexpr int WORD_Y = 173;
constexpr int STATUS_Y = 211;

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

// Plain ASCII from the interface's 4-bit fonts; the last character can differ
// in color (the wordmark's dot).
void centered(Strip& s, const lv_font_t& font, const char* text, int y, uint32_t rgb,
              uint32_t lastRgb) {
  if (y + font.line_height <= s.y0 || y >= s.y1) return;
  const lv_font_fmt_txt_dsc_t* d = static_cast<const lv_font_fmt_txt_dsc_t*>(font.dsc);
  int x = (W - textWidth(font, text)) / 2;
  for (; *text; text++) {
    lv_font_glyph_dsc_t g;
    if (!lv_font_get_glyph_dsc(&font, &g, static_cast<uint8_t>(*text),
                               static_cast<uint8_t>(text[1])) || g.resolved_font != &font) continue;
    const uint8_t* bits = d->glyph_bitmap + d->glyph_dsc[g.gid.index].bitmap_index;
    int top = y + font.line_height - font.base_line - g.box_h - g.ofs_y;
    for (int j = 0, i = 0; j < g.box_h; j++)
      for (int k = 0; k < g.box_w; k++, i++) {
        uint8_t v = i & 1 ? bits[i >> 1] & 15 : bits[i >> 1] >> 4;
        s.set(x + g.ofs_x + k, top + j, text[1] ? rgb : lastRgb, v * 17);
      }
    x += g.adv_w;
  }
}

void logo(Strip& s, int y) {
  const int x = (W - FINAGOTCHI_LOGO_WIDTH) / 2;
  for (int j = max(s.y0, y); j < min<int>(s.y1, y + FINAGOTCHI_LOGO_HEIGHT); j++)
    for (int i = 0; i < FINAGOTCHI_LOGO_WIDTH; i++) {
      uint16_t c = pgm_read_word(&finagotchi_logo[(j - y) * FINAGOTCHI_LOGO_WIDTH + i]);
      if (c != LOGO_KEY) s.px[(j - s.y0) * W + x + i] = swap16(c);
    }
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

template <typename Paint>
void compose(TFT_eSPI& tft, int from, int to, Paint paint) {
  from = max(from, 0);
  to = min(to, W);
  uint16_t* buf = static_cast<uint16_t*>(malloc(W * STRIP * sizeof(uint16_t)));
  if (!buf) return;   // the picture stays as it was; booting goes on
  tft.setSwapBytes(false);
  for (int y = from; y < to; y += STRIP) {
    Strip s = { buf, y, min(y + STRIP, to) };
    background(s);
    paint(s);
    tft.pushImage(0, y, W, s.y1 - s.y0, buf);
  }
  free(buf);
}

} // namespace

void bootscreen::splash(TFT_eSPI& tft, uint32_t durationMs) {
  constexpr uint32_t DROP_MS = 620;
  constexpr int DROP_FROM = -FINAGOTCHI_LOGO_HEIGHT;
  uint32_t started = millis();
  int at = DROP_FROM;
  auto paint = [&](Strip& s) {
    logo(s, at);
    centered(s, dm_sans_28, "finagotchi.", WORD_Y, INK, ACCENT);
  };
  compose(tft, 0, W, paint);

  // The logo drops in, dips a little past its spot and comes back up.
  for (uint32_t t = 0; at != LOGO_Y || t < DROP_MS; t = millis() - started) {
    float p = min(1.0f, t / static_cast<float>(DROP_MS)) - 1.0f;
    float eased = 1.0f + 2.2f * p * p * p + 1.2f * p * p;
    int next = t >= DROP_MS ? LOGO_Y : DROP_FROM + static_cast<int>(lroundf((LOGO_Y - DROP_FROM) * eased));
    int before = at;
    at = next;
    if (before != at)
      compose(tft, min(before, at), max(before, at) + FINAGOTCHI_LOGO_HEIGHT, paint);
    delay(5);
  }
  uint32_t spent = millis() - started;
  if (spent < durationMs) delay(durationMs - spent);
}

void bootscreen::status(TFT_eSPI& tft, const char* msg) {
  compose(tft, STATUS_Y, STATUS_Y + dm_sans_12.line_height, [&](Strip& s) {
    centered(s, dm_sans_28, "finagotchi.", WORD_Y, INK, ACCENT);
    centered(s, dm_sans_12, msg, STATUS_Y, INK_MUTED, INK_MUTED);
  });
}

void bootscreen::update(TFT_eSPI& tft, const Update& u, bool everything) {
  constexpr int BAR_X = 34, BAR_Y = 128, BAR_W = W - 2 * BAR_X, BAR_H = 24, PAD = 4;
  auto paint = [&](Strip& s) {
    centered(s, dm_sans_28, "Updating", 32, TEXT, TEXT);
    centered(s, dm_sans_16, u.subtitle, 68, TEXT, TEXT);
    pill(s, BAR_X, BAR_Y, BAR_W, BAR_H, TEXT);
    pill(s, BAR_X + PAD, BAR_Y + PAD, BAR_W - 2 * PAD, BAR_H - 2 * PAD, ACCENT);
    int fill = (BAR_W - 2 * PAD) * u.pct / 100;
    if (u.pct > 0) pill(s, BAR_X + PAD, BAR_Y + PAD, max(fill, BAR_H - 2 * PAD), BAR_H - 2 * PAD, REWARD);
    centered(s, dm_sans_16, u.line1, 178, u.error ? DANGER : INK, u.error ? DANGER : INK);
    centered(s, dm_sans_14, u.line2, 200, INK_MUTED, INK_MUTED);
  };
  if (everything) { compose(tft, 0, W, paint); return; }
  compose(tft, BAR_Y, BAR_Y + BAR_H, paint);
  compose(tft, 176, 222, paint);
}
