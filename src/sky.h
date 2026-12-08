/*
  sky.h — the landing page's pixel sky, shared by everything that draws a
  background: the LVGL screens (ui/theme.cpp), the pet sprite (pet.cpp) and
  the raw-TFT splash and update screens.

  The gradient is one dithered 8 px wide tile per theme. Stars, clouds and the
  cloud floor are plain rectangles, so nothing here needs a second framebuffer
  or heap. The pet sprite covers only part of the screen; because both sides
  draw from the same tile and cloud positions, its edges are invisible.
*/

#pragma once

#include <stdint.h>

namespace sky {

constexpr int SIZE = 240;
constexpr int TILE_W = 8;

// STAGE: the pet stands on a tall cloud that also carries the readouts.
// LIST: a low cloud for the control hint, and quieter clouds behind rows.
enum class Scene : uint8_t { STAGE, LIST };

constexpr int STAGE_FLOOR = 174;   // y of the solid part of the cloud floor
constexpr int LIST_FLOOR = 214;

constexpr uint32_t CLOUD = 0xF6FAFF;
constexpr uint32_t CLOUD_SHADE = 0xBDD7F0;

struct Rect { int16_t x, y, w, h; uint32_t rgb; };
using RectFn = void (*)(void* ctx, const Rect& r);

void setTheme(uint8_t id);        // same ids as the pet's scene themes
const uint16_t* tile();           // TILE_W x SIZE, RGB565 in panel byte order

// Everything in front of the gradient, back to front, in screen coordinates.
void eachRect(Scene scene, RectFn fn, void* ctx);

// Moves the clouds one pixel; calls back with the areas that changed.
void drift(Scene scene, RectFn changed, void* ctx);

} // namespace sky
