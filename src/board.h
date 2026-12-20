// board.h — per-board pins and Arduino-core compatibility shims.
//
// PCB v1 (ESP32-S3, Arduino-ESP32 2.x / Bluedroid) and PCB V2.3
// (ESP32-C5, Arduino-ESP32 3.3 / NimBLE) share every UI path; only the pin
// map, the LEDC API and the sleep wake source differ. Keep board pin numbers
// here so a new board revision is one block, not a hunt through the sources.

#pragma once

#include <Arduino.h>
#include <esp_arduino_version.h>

#if ESP_ARDUINO_VERSION_MAJOR >= 3
#define FG_ARDUINO3 1
#else
#define FG_ARDUINO3 0
#endif

#if defined(FINAGOTCHI_PCB_V23)
// PCB V2.3 — ESP32-C5-WROOM-1-N16R8 (pins from the V2.3 KiCad netlist).
constexpr uint8_t BOARD_CROWN_A      = 23;
constexpr uint8_t BOARD_CROWN_B      = 24;
constexpr uint8_t BOARD_CROWN_PUSH   = 4;    // 10k pull-up, active LOW; LP GPIO (wakes deep sleep)
constexpr uint8_t BOARD_CANCEL       = 28;   // BOOT button SW3, 10k pull-up, active LOW
constexpr uint8_t BOARD_CANCEL_LEVEL = LOW;
constexpr uint8_t BOARD_BUZZER       = 5;    // R8 1k -> piezo driver
constexpr uint8_t BOARD_MOTOR        = 8;    // R10 100R -> motor driver
constexpr uint8_t BOARD_BATTERY_ADC  = 1;    // R6/R7 1M/1M divider
constexpr const char* BOARD_NAME     = "PCB V2.3 (ESP32-C5)";
#else
// PCB v1 — ESP32-S3-WROOM-1-N8R2 (and the breadboard, which has no crown).
constexpr uint8_t BOARD_CROWN_A      = 15;
constexpr uint8_t BOARD_CROWN_B      = 16;
constexpr uint8_t BOARD_CROWN_PUSH   = 4;
constexpr uint8_t BOARD_CANCEL       = 7;    // 10k pull-down, active HIGH
constexpr uint8_t BOARD_CANCEL_LEVEL = HIGH;
constexpr uint8_t BOARD_BUZZER       = 17;
constexpr uint8_t BOARD_MOTOR        = 18;
constexpr uint8_t BOARD_BATTERY_ADC  = 5;
constexpr const char* BOARD_NAME     = "PCB v1 (ESP32-S3)";
#endif

// LEDC channels. Arduino-ESP32 3.x derives the timer from the channel
// (timer = (channel / 2) % 4), so buzzer, motor and backlight each get their
// own timer and ledcWriteTone on the buzzer never retunes the others.
constexpr uint8_t PWM_CH_BUZZER    = 0;
constexpr uint8_t PWM_CH_MOTOR     = 2;
#if defined(FINAGOTCHI_PCB_V23)
constexpr uint8_t PWM_CH_BACKLIGHT = 4;   // the C5 has 6 channels (0-5)
#else
constexpr uint8_t PWM_CH_BACKLIGHT = 6;   // unchanged on the S3
#endif

// Core 2.x addresses LEDC by channel, core 3.x by pin: every call takes both.
inline void fgPwmAttach(uint8_t pin, uint8_t ch, uint32_t freq, uint8_t res) {
#if FG_ARDUINO3
  ledcAttachChannel(pin, freq, res, ch);
#else
  ledcSetup(ch, freq, res);
  ledcAttachPin(pin, ch);
#endif
}

inline void fgPwmWrite(uint8_t pin, uint8_t ch, uint32_t duty) {
#if FG_ARDUINO3
  (void)ch;
  ledcWrite(pin, duty);
#else
  (void)pin;
  ledcWrite(ch, duty);
#endif
}

inline void fgPwmTone(uint8_t pin, uint8_t ch, uint32_t freq) {
#if FG_ARDUINO3
  (void)ch;
  ledcWriteTone(pin, freq);
#else
  (void)pin;
  ledcWriteTone(ch, freq);
#endif
}
