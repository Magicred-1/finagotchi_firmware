/*
  feedback.h — PCB v1 sound + haptics (buzzer on GPIO17, coin motor on
  GPIO18). Non-blocking: patterns are stepped by update() from the main
  loop, so the UI never stalls. On the breadboard build (no
  FINAGOTCHI_PCB_V1) every call compiles to a no-op — nothing to wire.
*/
#pragma once

namespace feedback {

void begin();     // pin/channel setup — call from setup()
void update();    // pattern player — call every loop()

void click();     // crown detent tick: 4 kHz blip + short PWM motor tap
void confirm();   // crown push / action: mid beep + tap
void back();      // crown long-push or optional cancel switch: low short blip
void chime();     // boot/wake: two-tone up-chime + tap
void purr();      // the pet was poked: three rising blips + tap
void fanfare();   // level up or a longer streak: four notes + a longer tap
void stop();      // silence both outputs and drive them LOW

// One switch for buzzer + motor (menu "Sound" row; main.cpp persists it).
// Muted: every pattern above is a no-op and anything playing stops.
void setMuted(bool muted);
bool muted();
// Motor taps use 80% PWM and cannot restart within the 120 ms rest period.

} // namespace feedback
