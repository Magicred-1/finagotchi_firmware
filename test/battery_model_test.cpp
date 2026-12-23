// Host test for src/battery_model.h (no Arduino needed):
//   g++ -std=c++17 -O2 -Wall -Wextra -I src test/battery_model_test.cpp -o /tmp/bm && /tmp/bm
// Simulates a cell sampled every 2 s, like power.cpp does.
#include "battery_model.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <random>

using batt::ChargeState;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

struct Sim {
  batt::Gauge g;
  uint32_t t = 0;
  std::mt19937 rng{1234};
  void step(double v, int noise = 0, int load = 60, bool host = false) {
    int n = 0;
    if (noise) n = std::uniform_int_distribution<int>(-noise, noise)(rng);
    g.update(t, static_cast<int>(std::lround(v)) + n, load, host);
    t += 2000;
  }
};

const char* nm(ChargeState s) { return s == ChargeState::ON_BATTERY ? "battery" : s == ChargeState::CHARGING ? "charging" : "full"; }

int main() {
  // 1. curve sanity
  CHECK(batt::devicePercent(3500) == 0, "3500 -> %d", batt::devicePercent(3500));
  CHECK(batt::devicePercent(3400) == 0, "3400");
  CHECK(batt::devicePercent(4160) == 100, "4160 -> %d", batt::devicePercent(4160));
  CHECK(batt::devicePercent(4200) == 100, "4200");
  int mid = batt::devicePercent(3840);
  CHECK(mid > 40 && mid < 55, "3840 -> %d", mid);
  int prev = -1;
  for (int mv = 3400; mv <= 4250; mv += 5) { int p = batt::devicePercent(mv); CHECK(p >= prev, "monotonic at %d", mv); prev = p; }

  // 2. discharge with noise and Wi-Fi dips: never "charging", % monotonic down
  {
    Sim s; double v = 4120; int last = 101; bool charged = false; int dips = 0;
    for (int i = 0; i < 6 * 3600 / 2; i++) {            // 6 h
      double vv = v;
      if (i % 15 == 0) { vv -= 45; dips++; }             // TLS burst caught by a sample
      s.step(vv, 12, 60);
      v -= 2.0 / 30.0;                                    // -2 mV/min
      if (v < 3480) v = 3480;
      if (s.g.state() != ChargeState::ON_BATTERY) charged = true;
      int p = s.g.percent();
      CHECK(p <= last || last == 101, "discharge %% rose %d -> %d at %u s", last, p, s.t / 1000);
      last = p;
    }
    CHECK(!charged, "false charge detection while discharging");
    CHECK(last <= 2, "end of discharge shows %d %%", last);
    std::printf("discharge: end %d %%, ocv %d mV, dips %d\n", last, s.g.ocvMv(), dips);
  }

  // 3. wall charger (no USB host): plug at 3.75 V, CC rise, CV flat, unplug
  {
    Sim s; double v = 3760;
    for (int i = 0; i < 300; i++) { s.step(v, 8); v -= 0.05; }          // 10 min on battery
    int before = s.g.percent();
    uint32_t plugT = s.t; uint32_t detT = 0;
    v += 85;                                                             // plug: +85 mV step
    int lastP = before; bool dropped = false; uint32_t fullT = 0;
    for (int i = 0; i < 2 * 3600 / 2; i++) {                             // 2 h
      if (v < 4200) v += 9.0 / 30.0; else v = 4200;                     // +9 mV/min, then CV
      s.step(v, 8, 60);
      if (!detT && s.g.state() == ChargeState::CHARGING) detT = s.t;
      if (!fullT && s.g.state() == ChargeState::FULL) fullT = s.t;
      int p = s.g.percent();
      if (p < lastP) dropped = true;
      lastP = p;
    }
    CHECK(detT && detT - plugT <= 60000, "charge detect took %u s", (detT - plugT) / 1000);
    CHECK(!dropped, "%% dropped while charging");
    CHECK(fullT != 0, "never reached full");
    CHECK(s.g.percent() == 100, "full shows %d", s.g.percent());
    std::printf("charger: %d %% -> detected after %u s, full after %u min, shows %d %%\n",
                before, (detT - plugT) / 1000, (fullT - plugT) / 60000, s.g.percent());
    // unplug: cell relaxes -30 mV over a minute then drains -2 mV/min
    uint32_t unT = s.t; uint32_t batT = 0;
    for (int i = 0; i < 900; i++) {
      double rel = i < 30 ? 4200 - i : 4170 - (i - 30) * 2.0 / 30.0;
      s.step(rel, 8, 60);
      if (!batT && s.g.state() == ChargeState::ON_BATTERY) batT = s.t;
    }
    CHECK(batT && batT - unT <= 8 * 60000, "unplug detect took %u s", (batT - unT) / 1000);
    std::printf("unplug: on battery after %u s, shows %d %%\n", (batT - unT) / 1000, s.g.percent());
  }

  // 4. USB host (computer): charging right away, full when flat at the top
  {
    Sim s; double v = 3900;
    s.step(v, 0, 60, true);
    CHECK(s.g.state() == ChargeState::CHARGING, "host -> %s", nm(s.g.state()));
    for (int i = 0; i < 3600; i++) { if (v < 4200) v += 0.3; else v = 4200; s.step(v, 5, 60, true); }
    CHECK(s.g.state() == ChargeState::FULL, "host top -> %s", nm(s.g.state()));
  }

  // 5. load step on battery (backlight + Wi-Fi off at once, -15 mV relief)
  {
    Sim s; double v = 3850;
    for (int i = 0; i < 300; i++) s.step(v, 6, 100);
    for (int i = 0; i < 600; i++) s.step(v + 15, 6, 40);
    CHECK(s.g.state() == ChargeState::ON_BATTERY, "load relief -> %s", nm(s.g.state()));
  }

  // 6b. boot while already on a wall charger (no step to see): the CC rise
  //     alone must flag charging within a few minutes
  {
    Sim s; double v = 3820; uint32_t det = 0;
    for (int i = 0; i < 900; i++) { v += 9.0 / 30.0; s.step(v, 8); if (!det && s.g.state() == ChargeState::CHARGING) det = s.t; }
    CHECK(det && det <= 8 * 60000, "boot-on-charger detect took %u s", det / 1000);
    std::printf("boot on charger: charging after %u s\n", det / 1000);
  }

  // 6. no cell (USB only): percent -1
  {
    Sim s; s.step(100); CHECK(s.g.percent() == -1, "no cell -> %d", s.g.percent());
  }

  std::printf(fails ? "%d FAILED\n" : "all battery model checks passed\n", fails);
  return fails ? 1 : 0;
}
