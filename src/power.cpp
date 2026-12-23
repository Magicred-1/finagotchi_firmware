/*
  power.cpp — see power.h. Hardware side of the fuel gauge (ADC, USB host
  detection, NVS calibration), the power levels and the boot guard.

  Measurement (PCB V2.3): VBAT -> R6 1M -> VBAT_SENSE (GPIO1, ADC1_CH0)
  -> R7 1M -> GND, C8 100 nF on the node. The 1M/1M divider only draws
  ~2 uA from the cell; C8 holds the node so the ADC's sampling capacitor
  reads it without sagging (tau = 0.5 M x 100 nF = 50 ms, samples are
  2 s apart). Reads use the core's eFuse-calibrated analogReadMilliVolts
  at 12 dB attenuation (VBAT/2 = 1.5-2.1 V, mid-range), 12 samples,
  trimmed mean. A per-unit trim against a multimeter ("batt cal <mV>")
  removes the divider tolerance (1 % resistors -> up to +/-20 mV).
*/

#include "power.h"
#include "board.h"
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <soc/soc_caps.h>
#include <algorithm>
#if FG_ARDUINO3 && SOC_USB_SERIAL_JTAG_SUPPORTED
#include <HWCDC.h>
#endif

namespace {

// Only PCB V2.3/V2.4 has what this relies on (1M/1M divider on an ADC1 pin,
// charger load sharing). Other builds get the gauge but never gate or sleep.
#if defined(FINAGOTCHI_PCB_V23)
constexpr bool GUARD = true;
#else
constexpr bool GUARD = false;
#endif
constexpr float    VBAT_DIVIDER    = 2.0f;   // R6 1M / R7 1M
constexpr uint32_t SAMPLE_MS       = 2000;
constexpr int      NO_CELL_MV      = 2500;   // divider reads nothing: no cell
// Levels (OCV estimate, mV). Hysteresis keeps a cell hovering at a boundary
// from flapping Wi-Fi on and off.
constexpr int      LOW_ENTER_MV    = 3680;   // ~10 %
constexpr int      LOW_EXIT_MV     = 3740;
constexpr int      CRIT_ENTER_MV   = 3600;   // ~3 %
constexpr int      CRIT_EXIT_MV    = 3660;
constexpr int      EMPTY_MV        = batt::kEmptyMv;   // 3500, = 0 %
constexpr int      EMPTY_SAMPLES   = 5;      // 10 s below EMPTY_MV
// A boot must not start below this: splash + BLE init + the first Wi-Fi
// association would sit right on the cut-off.
constexpr int      BOOT_MIN_MV     = 3550;
// Timer wake from a flat-cell sleep: resume only once a charger has clearly
// put charge back (charging terminal voltage, so above BOOT_MIN_MV).
constexpr int      RESUME_MV       = 3700;
constexpr int      OTA_MIN_PCT     = 40;
constexpr uint32_t BROWNOUT_RESET_AFTER_MS = 10UL * 60UL * 1000UL;
constexpr uint64_t FLAT_RECHECK_US = 30ULL * 60ULL * 1000000ULL;
constexpr uint32_t RTC_MAGIC       = 0xF1A9B00Fu;

batt::Gauge gauge;
float    calScale = 1.0f;
bool     adcReady = false;
uint32_t lastSample = 0;
power::Level lvl = power::Level::Normal;
bool     lvlEdge = false;
int      emptyCount = 0;
bool     wifiOn = false;
bool     motorOn = false;
uint8_t  blDuty = 0;
bool     safe = false;
int      lastRawMv = 0;

// Survive software/brownout resets (not power loss): brownout loop counter.
RTC_NOINIT_ATTR uint32_t rtcMagic;
RTC_NOINIT_ATTR uint32_t rtcBrownouts;

void adcInit() {
  if (adcReady) return;
  analogReadResolution(12);
  analogSetPinAttenuation(BOARD_BATTERY_ADC, ADC_11db);   // = ADC_ATTEN_DB_12 on core 3
#ifdef BOARD_VBUS_SENSE_PIN
  pinMode(BOARD_VBUS_SENSE_PIN, INPUT);           // external divider pulls it down
#endif
  Preferences p;
  if (p.begin("power", true)) {
    calScale = p.getFloat("vcal", 1.0f);
    p.end();
  }
  if (!(calScale > 0.9f && calScale < 1.1f)) calScale = 1.0f;
  adcReady = true;
}

// Cell voltage in mV before calibration (trimmed mean of 12 reads).
int readRawMv() {
  adcInit();
  uint16_t s[12];
  for (auto& v : s) v = static_cast<uint16_t>(analogReadMilliVolts(BOARD_BATTERY_ADC));
  std::sort(s, s + 12);
  uint32_t sum = 0;
  for (int i = 2; i < 10; i++) sum += s[i];
  return static_cast<int>(sum / 8 * VBAT_DIVIDER);
}

int readMv() {
  lastRawMv = readRawMv();
  return static_cast<int>(lastRawMv * calScale + 0.5f);
}

bool hostPlugged() {
#ifdef BOARD_VBUS_SENSE_PIN
  if (digitalRead(BOARD_VBUS_SENSE_PIN) == HIGH) return true;   // divider: VBUS up
#endif
#if FG_ARDUINO3 && SOC_USB_SERIAL_JTAG_SUPPORTED && ARDUINO_USB_CDC_ON_BOOT
  return HWCDC::isPlugged();   // SOF frames from a USB host = VBUS present
#else
  return false;
#endif
}

// System current while on battery, for IR compensation. Rough budget for
// PCB V2.3: C5 + UI loop ~35 mA, backlight up to ~22 mA (R19 10 R),
// associated Wi-Fi in modem sleep ~25 mA average, BLE ~5 mA.
int loadMa() {
  int ma = 35 + 5;
  ma += 22 * blDuty / 255;
  if (wifiOn) ma += 25;
  return ma;
}

uint8_t capFor(power::Level l) {
  switch (l) {
    case power::Level::Normal:   return 255;
    case power::Level::Low:      return 160;
    default:                     return 80;
  }
}

const char* levelName(power::Level l) {
  switch (l) {
    case power::Level::Normal:   return "normal";
    case power::Level::Low:      return "low";
    case power::Level::Critical: return "critical";
    case power::Level::Empty:    return "empty";
  }
  return "?";
}

const char* stateName(batt::ChargeState s) {
  switch (s) {
    case batt::ChargeState::ON_BATTERY: return "on battery";
    case batt::ChargeState::CHARGING:   return "charging";
    case batt::ChargeState::FULL:       return "full";
  }
  return "?";
}

void updateLevel() {
  power::Level next = lvl;
  if (!GUARD || !gauge.present() || power::externalPower()) {
    next = power::Level::Normal;   // V2.3 load sharing: VBUS runs the system
    emptyCount = 0;
  } else {
    const int v = gauge.ocvMv();
    switch (lvl) {
      case power::Level::Normal:
        if (v < CRIT_ENTER_MV) next = power::Level::Critical;
        else if (v < LOW_ENTER_MV) next = power::Level::Low;
        break;
      case power::Level::Low:
        if (v < CRIT_ENTER_MV) next = power::Level::Critical;
        else if (v > LOW_EXIT_MV) next = power::Level::Normal;
        break;
      case power::Level::Critical:
      case power::Level::Empty:
        if (v > LOW_EXIT_MV) next = power::Level::Normal;
        else if (v > CRIT_EXIT_MV) next = power::Level::Low;
        else next = power::Level::Critical;
        break;
    }
    emptyCount = v < EMPTY_MV ? emptyCount + 1 : 0;
    if (emptyCount >= EMPTY_SAMPLES) next = power::Level::Empty;
  }
  if (next != lvl) {
    Serial.printf("POWER: level %s -> %s (ocv %d mV, %d %%)\n", levelName(lvl),
                  levelName(next), gauge.ocvMv(), gauge.percent());
    lvl = next;
    lvlEdge = true;
  }
}

}  // namespace

namespace power {

BootAction begin() {
  adcInit();
  const esp_reset_reason_t rr = esp_reset_reason();
  if (rtcMagic != RTC_MAGIC || rr == ESP_RST_POWERON) {
    rtcMagic = RTC_MAGIC;
    rtcBrownouts = 0;
  }
  if (rr == ESP_RST_BROWNOUT) rtcBrownouts++;

  const int mv = readMv();
  const bool cell = mv >= NO_CELL_MV;
  const bool host = hostPlugged();
  const esp_sleep_wakeup_cause_t wake = esp_sleep_get_wakeup_cause();
  gauge.update(millis(), mv, loadMa(), host);
  Serial.printf("POWER: boot VBAT %d mV%s, reset %d, wake %d, brownouts %lu\n", mv,
                cell ? "" : " (no cell: USB power)", static_cast<int>(rr),
                static_cast<int>(wake), static_cast<unsigned long>(rtcBrownouts));

  if (!GUARD) return BootAction::RUN;

  if (wake == ESP_SLEEP_WAKEUP_TIMER) {
    // Flat-cell re-check: back to sleep unless a charger brought it back.
    if (cell && mv < RESUME_MV) return BootAction::SLEEP_SILENT;
  }
  // Level from the boot reading, so setup() already respects it (no Wi-Fi
  // join on a critical cell that the first loop sample would then cancel).
  updateLevel();
  if (cell && !host) {
    if (mv < BOOT_MIN_MV) return BootAction::SLEEP_WITH_NOTE;
    // A brownout reset on a weak cell: the next one would follow the same
    // radio burst. Treat it as flat instead of looping.
    if (rr == ESP_RST_BROWNOUT && mv < RESUME_MV) return BootAction::SLEEP_WITH_NOTE;
  }
  if (rtcBrownouts >= 3) {
    safe = true;
    Serial.println("POWER: repeated brownouts, safe mode (Wi-Fi off for 10 min)");
    return BootAction::RUN_SAFE;
  }
  return BootAction::RUN;
}

void update(uint32_t nowMs) {
  if (safe && nowMs > BROWNOUT_RESET_AFTER_MS) {
    safe = false;
    lvlEdge = true;   // let the loop re-enable Wi-Fi
    Serial.println("POWER: safe mode over");
  }
  if (rtcBrownouts && nowMs > BROWNOUT_RESET_AFTER_MS) rtcBrownouts = 0;
  if (nowMs - lastSample < SAMPLE_MS) return;
  if (motorOn) return;   // a motor pulse sags the cell; sample after it
  lastSample = nowMs;
  wifiOn = WiFi.getMode() != WIFI_OFF && WiFi.status() == WL_CONNECTED;
  gauge.update(nowMs, readMv(), loadMa(), hostPlugged());
  updateLevel();
}

int percent() { return gauge.percent(); }
int ocvMv() { return gauge.present() ? gauge.ocvMv() : 0; }

int vbatNowMv() { return readMv(); }

int percentNow() {
  int mv = readMv();
  if (mv < NO_CELL_MV) return 100;
  return batt::devicePercent(mv);
}

batt::ChargeState chargeState() { return gauge.state(); }

bool externalPower() {
  return gauge.hostPlugged() || gauge.state() != batt::ChargeState::ON_BATTERY;
}

Level level() { return lvl; }

bool levelChanged() {
  bool e = lvlEdge;
  lvlEdge = false;
  return e;
}

bool safeMode() { return safe; }

bool motorAllowed() { return lvl == Level::Normal; }

bool wifiAllowed() {
  if (safe && !externalPower()) return false;
  return lvl == Level::Normal || lvl == Level::Low;
}

bool otaAllowed() {
  if (!gauge.present() || externalPower()) return true;
  return percentNow() >= OTA_MIN_PCT;
}

uint8_t capBacklight(uint8_t duty) {
  const uint8_t cap = capFor(lvl);
  blDuty = duty > cap ? cap : duty;
  return blDuty;
}

uint8_t backlightDuty() { return blDuty; }

void noteWifi(bool connected) { wifiOn = connected; }
void noteMotor(bool on) { motorOn = on; }

void sleepUntilCrown(bool flatCell) {
  // Active-LOW crown push. The C5 has no ext0; ext1 any-low does the job.
  const gpio_num_t wakePin = static_cast<gpio_num_t>(BOARD_CROWN_PUSH);
#if !FG_ARDUINO3 || SOC_PM_SUPPORT_EXT0_WAKEUP
  esp_err_t err = esp_sleep_enable_ext0_wakeup(wakePin, 0);
#else
  esp_err_t err = esp_sleep_enable_ext1_wakeup_io(1ULL << BOARD_CROWN_PUSH,
                                                  ESP_EXT1_WAKEUP_ANY_LOW);
#endif
  if (flatCell) esp_sleep_enable_timer_wakeup(FLAT_RECHECK_US);
  Serial.printf("POWER: deep sleep (%s), wake on GPIO%d%s (%s)\n",
                flatCell ? "flat cell" : "requested", static_cast<int>(wakePin),
                flatCell ? " or 30 min charger check" : "", esp_err_to_name(err));
  Serial.flush();
  esp_deep_sleep_start();
}

void printStatus() {
  int sl = gauge.slopeMvPerMin10();
  Serial.printf("BATT: %d mV measured (raw %d, cal %.4f), ocv %d mV, %d %%, %s, "
                "level %s, slope %s%d.%d mV/min, usb host %s, backlight %u/255, "
                "safe %s, brownouts %lu\n",
                static_cast<int>(lastRawMv * calScale), lastRawMv,
                static_cast<double>(calScale), ocvMv(), gauge.percent(),
                stateName(gauge.state()), levelName(lvl), sl < 0 ? "-" : "",
                abs(sl) / 10, abs(sl) % 10, gauge.hostPlugged() ? "yes" : "no",
                blDuty, safe ? "yes" : "no", static_cast<unsigned long>(rtcBrownouts));
}

void calibrate(int actualMv) {
  int raw = readRawMv();
  float scale = 1.0f;
  if (actualMv > 0) {
    if (raw < NO_CELL_MV) {
      Serial.println("BATT: no cell detected, calibration unchanged");
      return;
    }
    scale = static_cast<float>(actualMv) / static_cast<float>(raw);
    if (!(scale > 0.9f && scale < 1.1f)) {
      Serial.printf("BATT: %d mV vs measured %d mV is more than 10 %% off, "
                    "calibration unchanged (check the meter / divider)\n", actualMv, raw);
      return;
    }
  }
  calScale = scale;
  Preferences p;
  if (p.begin("power", false)) {
    p.putFloat("vcal", calScale);
    p.end();
  }
  Serial.printf("BATT: calibration %.4f saved (raw %d mV -> %d mV)\n",
                static_cast<double>(calScale), raw, static_cast<int>(raw * calScale));
}

}  // namespace power
