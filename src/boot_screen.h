/*
  boot_screen.h — the two moments without LVGL: the splash at power-on (the
  app's launch animation: the brand symbol on navy) and update mode (the
  interface's sky). Both are composed a few rows at a time in a small buffer
  that is freed again, so nothing flickers and the update's TLS heap stays
  free.
*/

#pragma once

#include <TFT_eSPI.h>

namespace bootscreen {

void splash(TFT_eSPI& tft, uint32_t durationMs);
void status(TFT_eSPI& tft, const char* msg);   // small line under the wordmark

struct Update {
  const char* subtitle = "";
  int pct = 0;
  const char* line1 = "";                      // on the cloud
  const char* line2 = "";
  bool error = false;
};
void update(TFT_eSPI& tft, const Update& u, bool everything);

} // namespace bootscreen
