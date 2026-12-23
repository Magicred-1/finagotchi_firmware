/*
  power.h — battery gauge, charge detection and brownout guard.

  One owner for everything the battery decides:
    - the % and charge state the UI shows (battery_model.h does the math)
    - the power level that gates the heavy loads, so a low cell never sees
      a Wi-Fi burst + motor + full backlight at the same time:
        NORMAL   >= 3.74 V (exit), everything allowed
        LOW      <  3.68 V: backlight capped, no haptics, Wi-Fi TX 11 dBm
        CRITICAL <  3.60 V: Wi-Fi off (BLE stays), backlight dim
        EMPTY    <  3.50 V for 10 s: save state, deep sleep, crown wakes
      (open-circuit estimate; any external power = NORMAL, because on V2.3
      the charger's load sharing runs the system from VBUS)
    - the boot guard: never start radios on a cell that cannot carry them,
      and stop a brownout reset loop from hammering a flat battery
    - the panel backlight PWM (PCB V2: Q5 on DISPLAY_BL)
*/
#pragma once

#include <Arduino.h>
#include "battery_model.h"

namespace power {

// (Not LOW/HIGH: Arduino defines those as macros.)
enum class Level : uint8_t { Normal = 0, Low = 1, Critical = 2, Empty = 3 };

enum class BootAction : uint8_t {
  RUN = 0,          // normal boot
  RUN_SAFE,         // repeated brownouts: boot, but keep Wi-Fi off
  SLEEP_SILENT,     // timer wake on a still-flat cell: straight back to sleep
  SLEEP_WITH_NOTE,  // flat cell on a user wake: show "charge me", then sleep
};

// Call first thing in setup(), before the display or radios draw current.
BootAction begin();

// Every loop pass; samples every 2 s.
void update(uint32_t nowMs);

int  percent();             // 0..100 for the UI, -1 = no cell / unknown
int  ocvMv();               // load-compensated cell voltage estimate
int  vbatNowMv();           // fresh blocking read (OTA mode, diagnostics)
int  percentNow();          // fresh read -> %, 100 when no cell (USB only)
batt::ChargeState chargeState();
bool externalPower();       // charging, full, or a USB host present
Level level();
bool levelChanged();        // edge since the last call (loop drains it)
bool safeMode();            // boot after repeated brownouts

bool motorAllowed();
bool wifiAllowed();
bool otaAllowed();          // >= 40 % or external power

// The backlight duty to actually write (0..255), capped by the power level.
uint8_t capBacklight(uint8_t duty);

// Load hints for IR compensation (cheap, call when they change).
void noteWifi(bool connected);
void noteMotor(bool on);

// Deep sleep until the crown is pushed (and every 30 min to re-check a
// charger when the cell was flat). Never returns.
[[noreturn]] void sleepUntilCrown(bool flatCell);

// "batt" serial command / boot log line.
void printStatus();
// "batt cal <mV>": scale the ADC so the current reading equals a
// multimeter measurement; stored in NVS. 0 resets the calibration.
void calibrate(int actualMv);

}  // namespace power
