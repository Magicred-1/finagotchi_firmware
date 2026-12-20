/*
  LVGL v9 configuration for the Finagotchi firmware (240x240 RGB565 ST7789).

  Anything left out falls back to the defaults in lv_conf_internal.h — only
  the settings this firmware actually cares about are pinned here:
  - RGB565_SWAPPED render format: the panel expects big-endian pixels and
    LVGL can render them directly, so the flush pushes bytes verbatim (no
    swap pass anywhere). The pet's TFT_eSprite framebuffer is already
    big-endian (canvas uses the SWAPPED format too); token-logo PROGMEM
    arrays are native little-endian and use normal RGB565 image
    descriptors — the blend unit swaps them during composition.
  - heap via the C library (shares the ESP32 heap with BLE/Wi-Fi instead of
    a fixed LVGL pool)
  - log routed through a print callback (registered in ui/display.cpp)
  - DM Sans text with Montserrat as the fallback for symbols
*/

#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_FORMAT_DEFAULT LV_COLOR_FORMAT_RGB565_SWAPPED
#define LV_GRADIENT_MAX_STOPS 5

/* Memory: straight to malloc/free (ESP32 heap). LV_MEM_SIZE is unused then. */
#define LV_USE_STDLIB_MALLOC    LV_STDLIB_CLIB
#define LV_USE_STDLIB_STRING    LV_STDLIB_CLIB
#define LV_USE_STDLIB_SPRINTF   LV_STDLIB_CLIB

/* Logging: ui/display.cpp registers a Serial print callback. */
#define LV_USE_LOG 1
#define LV_LOG_LEVEL LV_LOG_LEVEL_WARN
#define LV_LOG_PRINTF 0
#define LV_LOG_USE_TIMESTAMP 0
#define LV_LOG_USE_FILE_LINE 1

/* Default dark theme; ui/theme.cpp overrides the colors per widget. */
#define LV_USE_THEME_DEFAULT 1
#define LV_THEME_DEFAULT_DARK 1
#define LV_FONT_CUSTOM_DECLARE LV_FONT_DECLARE(dm_sans_14)
#define LV_FONT_DEFAULT &dm_sans_14

/* DM Sans (ui/dm_sans_*.c) has no icons: LV_SYMBOL_* glyphs fall back to the
   Montserrat of the same size, so every size in use stays enabled here. */
#define LV_FONT_MONTSERRAT_12 1
#define LV_FONT_MONTSERRAT_14 1
#define LV_FONT_MONTSERRAT_16 1
#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_28 1

/* Widgets the UI layer uses. */
#define LV_USE_CANVAS  1
#define LV_USE_IMAGE   1
#define LV_USE_LABEL   1
#define LV_USE_BAR     1
#define LV_USE_ARC     1
#define LV_USE_SPINNER 1
#define LV_USE_BUTTON  1
#define LV_USE_QRCODE  1   /* wallet screen: 1-bit QR buffer */

#endif /* LV_CONF_H */
