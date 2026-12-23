/*
  battery_model.h — single-cell LiPo fuel gauge math, no Arduino dependency
  (host-tested by test/battery_model_test.cpp: g++ -std=c++17).

  Inputs, one sample every ~2 s from power.cpp:
    - terminal voltage at the cell (VBAT_SENSE x2, ADC-calibrated)
    - estimated load current (backlight, radio, motor) for IR compensation
    - whether a USB host is talking to the device (proof of VBUS)

  Outputs:
    - ocvMv(): load-compensated, filtered open-circuit voltage estimate
    - percent(): what the UI shows — 0 % is the firmware cut-off (3.50 V),
      monotonic while discharging / charging, at most 1 % per 20 s
    - state(): ON_BATTERY / CHARGING / FULL

  Charge detection without a STAT or VBUS line (PCB V2.3 routes neither to
  the ESP): plugging a charger steps the cell voltage up by the charge
  current x internal resistance (+50-100 mV within seconds, while a running
  device only ever drifts down), then CC charging raises it several mV per
  minute. Unplugging steps it back down. A USB host (computer) is detected
  directly through the USB Serial/JTAG SOF frames and short-circuits the
  guesswork.
*/
#pragma once

#include <stdint.h>

namespace batt {

enum class ChargeState : uint8_t { ON_BATTERY = 0, CHARGING = 1, FULL = 2 };

// Rested single-cell LiPo, 25 °C (typical published curve). mV -> SoC %.
struct OcvPoint { uint16_t mv; uint8_t soc; };
constexpr OcvPoint kOcvCurve[] = {
  {3270, 0},  {3610, 5},  {3690, 10}, {3710, 15}, {3730, 20}, {3750, 25},
  {3770, 30}, {3790, 35}, {3800, 40}, {3820, 45}, {3840, 50}, {3850, 55},
  {3870, 60}, {3910, 65}, {3950, 70}, {3980, 75}, {4020, 80}, {4080, 85},
  {4110, 90}, {4150, 95}, {4200, 100},
};
constexpr int kOcvPoints = sizeof(kOcvCurve) / sizeof(kOcvCurve[0]);

// Firmware window: 0 % = the shutdown voltage (below it the 3V3 rail has no
// margin for a radio burst), 100 % = what a charged cell rests at.
constexpr uint16_t kEmptyMv = 3500;
constexpr uint16_t kFullMv  = 4160;

// Interpolated SoC in tenths of a percent (0..1000) for an OCV in mV.
inline int socPermille(int mv) {
  if (mv <= kOcvCurve[0].mv) return 0;
  if (mv >= kOcvCurve[kOcvPoints - 1].mv) return 1000;
  for (int i = 1; i < kOcvPoints; i++) {
    if (mv <= kOcvCurve[i].mv) {
      const OcvPoint& a = kOcvCurve[i - 1];
      const OcvPoint& b = kOcvCurve[i];
      return a.soc * 10 + (mv - a.mv) * (b.soc - a.soc) * 10 / (b.mv - a.mv);
    }
  }
  return 1000;
}

// Device percentage (0..100) for an OCV: SoC rescaled to the firmware window.
inline int devicePercent(int mv) {
  const int lo = socPermille(kEmptyMv), hi = socPermille(kFullMv);
  int s = socPermille(mv);
  if (s <= lo) return 0;
  if (s >= hi) return 100;
  return (s - lo) * 100 / (hi - lo);
}

struct GaugeConfig {
  uint16_t rIntMilliohm   = 200;   // cell + protection FETs
  uint16_t chargeDropMv   = 80;    // terminal - OCV while CC charging
  int16_t  stepMv         = 35;    // fast-vs-slow jump that means (un)plug
  int16_t  riseMvPerMin10 = 30;    // +3.0 mV/min sustained = charging
  int16_t  fallMvPerMin10 = -15;   // -1.5 mV/min sustained = on battery
  uint16_t fullMv         = 4150;  // charging + flat above this = full
};

class Gauge {
 public:
  explicit Gauge(const GaugeConfig& c = GaugeConfig()) : cfg_(c) {}

  // vTermMv: measured cell voltage; loadMa: estimated system current while
  // on battery; hostPlugged: USB host present (VBUS proven).
  void update(uint32_t nowMs, int vTermMv, int loadMa, bool hostPlugged) {
    host_ = hostPlugged;
    if (vTermMv < 2500) {            // divider reads nothing: no cell
      present_ = false;
      return;
    }
    // While on battery the terminal sags by I*R; compensate. While a charger
    // runs the system (V2.3 load-sharing), the cell sees no system load.
    int comp = state_ == ChargeState::ON_BATTERY && !hostPlugged
                   ? loadMa * cfg_.rIntMilliohm / 1000 : 0;
    int v = vTermMv + comp;

    if (!present_ || !started_) {
      present_ = true;
      started_ = true;
      fast_ = slow_ = v * 16;
      for (int i = 0; i < kMinutes; i++) minute_[i] = v;
      minuteAcc_ = 0; minuteN_ = 0; minuteIdx_ = 0; minutesFilled_ = 1;
      minuteStart_ = nowMs;
      lastShownStep_ = nowMs;
      warmup_ = 0;
      state_ = hostPlugged ? ChargeState::CHARGING : ChargeState::ON_BATTERY;
      shown_ = devicePercent(estimateOcv(v));
      lastSample_ = nowMs;
      return;
    }

    // Two EMAs on a 2 s cadence: fast ~10 s, slow ~2 min (x16 fixed point).
    fast_ += (v * 16 - fast_) / 5;
    slow_ += (v * 16 - slow_) / 60;
    // Warm-up (first 30 s): one odd seed sample must not look like a plug
    // step, so the slow filter just follows the fast one.
    if (warmup_ < 15) {
      warmup_++;
      slow_ = fast_;
    }

    minuteAcc_ += v;
    minuteN_++;
    if (nowMs - minuteStart_ >= 60000) {
      minuteIdx_ = (minuteIdx_ + 1) % kMinutes;
      minute_[minuteIdx_] = minuteAcc_ / minuteN_;
      if (minutesFilled_ < kMinutes) minutesFilled_++;
      minuteAcc_ = 0;
      minuteN_ = 0;
      minuteStart_ = nowMs;
      classifyTrend();
    }

    int jump = (fast_ - slow_) / 16;
    bool stepUp = jump > cfg_.stepMv;
    bool stepDown = jump < -cfg_.stepMv;

    ChargeState next = state_;
    if (hostPlugged) {
      next = (fastMv() >= cfg_.fullMv && flatMinutes_ >= 5) ? ChargeState::FULL
                                                             : ChargeState::CHARGING;
      if (state_ == ChargeState::FULL && fastMv() >= cfg_.fullMv - 60) next = ChargeState::FULL;
    } else {
      switch (state_) {
        case ChargeState::ON_BATTERY:
          if (stepUp || risingMinutes_ >= 3) next = ChargeState::CHARGING;
          break;
        case ChargeState::CHARGING:
          if (stepDown || fallingMinutes_ >= 3) next = ChargeState::ON_BATTERY;
          else if (fastMv() >= cfg_.fullMv && flatMinutes_ >= 5) next = ChargeState::FULL;
          break;
        case ChargeState::FULL:
          if (stepDown || fallingMinutes_ >= 3) next = ChargeState::ON_BATTERY;
          break;
      }
    }
    if (next != state_) {
      // A step re-baselines both filters so one event is not counted twice.
      slow_ = fast_;
      risingMinutes_ = fallingMinutes_ = flatMinutes_ = 0;
      state_ = next;
    }

    stepShown(nowMs);
    lastSample_ = nowMs;
  }

  bool present() const { return present_; }
  bool hostPlugged() const { return host_; }
  ChargeState state() const { return state_; }
  int fastMv() const { return fast_ / 16; }
  // Best OCV estimate (charging: terminal minus the charge overpotential).
  int ocvMv() const { return estimateOcv(fastMv()); }
  int percent() const { return present_ ? shown_ : -1; }
  // Unsmoothed percentage for one-shot checks (OTA guard).
  int rawPercent() const { return devicePercent(ocvMv()); }
  // mV per minute over the last minutes, x10 (for logs).
  int slopeMvPerMin10() const { return slope10_; }

 private:
  static constexpr int kMinutes = 6;

  int estimateOcv(int v) const {
    return state_ == ChargeState::CHARGING ? v - cfg_.chargeDropMv : v;
  }

  void classifyTrend() {
    if (minutesFilled_ < 3) return;
    int span = minutesFilled_ - 1 < 3 ? minutesFilled_ - 1 : 3;
    int now = minute_[minuteIdx_];
    int then = minute_[(minuteIdx_ + kMinutes - span) % kMinutes];
    slope10_ = (now - then) * 10 / span;
    risingMinutes_  = slope10_ >= cfg_.riseMvPerMin10 ? risingMinutes_ + 1 : 0;
    fallingMinutes_ = slope10_ <= cfg_.fallMvPerMin10 ? fallingMinutes_ + 1 : 0;
    flatMinutes_    = (slope10_ > -10 && slope10_ < 10) ? flatMinutes_ + 1 : 0;
  }

  void stepShown(uint32_t nowMs) {
    if (nowMs - lastShownStep_ < 20000) return;
    lastShownStep_ = nowMs;
    int target = state_ == ChargeState::FULL ? 100 : devicePercent(ocvMv());
    if (state_ == ChargeState::CHARGING && target > 99) target = 99;
    if (state_ == ChargeState::ON_BATTERY) {
      if (target < shown_) shown_--;                 // drain: 1 % per step
      else if (target > shown_ + 8) shown_++;        // misread / swapped cell
    } else {
      if (target > shown_) shown_++;                 // charge: never drops
    }
  }

  GaugeConfig cfg_;
  bool started_ = false, present_ = false, host_ = false;
  ChargeState state_ = ChargeState::ON_BATTERY;
  int32_t fast_ = 0, slow_ = 0;
  int minute_[kMinutes] = {};
  int32_t minuteAcc_ = 0;
  int minuteN_ = 0, minuteIdx_ = 0, minutesFilled_ = 0;
  uint32_t minuteStart_ = 0, lastSample_ = 0, lastShownStep_ = 0;
  int slope10_ = 0;
  int risingMinutes_ = 0, fallingMinutes_ = 0, flatMinutes_ = 0;
  int shown_ = 0;
  int warmup_ = 0;
};

}  // namespace batt
