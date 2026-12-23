/*
  feedback.cpp — PCB v1 sound + haptics.

  Hardware (v1.6 schematic): piezo buzzer BZ1 is wired 3V3 -> BZ1 -> Q1
  (MMBT3904); GPIO17 PWM on Q1's base switches the piezo's low side (R17
  across the piezo is the discharge path so every PWM cycle swings).
  The coin motor sits between 3V3 and J4 pad 2 (MOTOR_NEG), switched to
  GND by Q2 (AO3400) from GPIO18 — GPIO18 HIGH = motor on.

  Both drivers are non-blocking: each call queues a short buzzer pattern and
  an independent 80%-duty motor pulse. Repeated events cannot extend a pulse
  or bypass its rest period, so rapid crown rotation cannot hold the motor on
  and drag down the 3V3 rail. Both outputs use the Arduino-ESP32 core 2.x
  LEDC API, with separate timers for the buzzer and motor.
*/

#include "feedback.h"
#include "board.h"
#include "power.h"

#ifdef FINAGOTCHI_PCB_V1

#include <Arduino.h>

namespace {

constexpr uint8_t BUZZER_PIN = BOARD_BUZZER;   // piezo driver (v1: Q1 base, GPIO17)
constexpr uint8_t MOTOR_PIN  = BOARD_MOTOR;    // motor driver (v1: Q2 gate, GPIO18)
constexpr uint8_t BUZZ_CH    = PWM_CH_BUZZER;
constexpr uint8_t MOTOR_CH   = PWM_CH_MOTOR;   // timer 1; channels 0/1 share the buzzer timer
constexpr int     BUZZ_RES   = 10;
constexpr int     MOTOR_RES  = 8;
constexpr uint32_t MOTOR_FREQ = 20000;
constexpr uint8_t MOTOR_DUTY = 204;  // 80% average drive
constexpr uint32_t MOTOR_REST_MS = 120;

struct Step { uint16_t freq; uint8_t ms; };

// steps per event (freq 0 = silence gap); patterns end with ms==0
const Step PAT_CLICK[]   = { {4000, 8},  {0, 17},  {0, 0} };
const Step PAT_CONFIRM[] = { {2600, 35}, {0, 40},  {0, 0} };
const Step PAT_BACK[]    = { {1800, 30}, {0, 0} };
const Step PAT_CHIME[]   = { {2620, 60}, {3300, 60}, {0, 0} };
const Step PAT_PURR[]    = { {2620, 28}, {0, 30}, {3300, 28}, {0, 30}, {3930, 45}, {0, 0} };
const Step PAT_FANFARE[] = { {2620, 70}, {0, 25}, {3300, 70}, {0, 25}, {3930, 70}, {0, 40},
                             {5240, 150}, {0, 0} };

const Step* active = nullptr;
uint8_t  stepIdx = 0;
uint32_t stepEnd = 0;
uint32_t motorPulseEnd = 0;
uint32_t motorNextStart = 0;
bool motorOn = false;
bool isMuted = false;

void play(const Step* pat, uint8_t motorMs) {
  if (isMuted) return;
  active = pat;
  stepIdx = 0;
  stepEnd = 0;      // update() applies step 0 on the next loop pass

  uint32_t now = millis();
  if (!motorMs || motorOn || static_cast<int32_t>(now - motorNextStart) < 0) return;
  if (!power::motorAllowed()) return;   // low cell: sound only
  fgPwmWrite(MOTOR_PIN, MOTOR_CH, MOTOR_DUTY);
  motorOn = true;
  power::noteMotor(true);
  motorPulseEnd = now + motorMs;
  motorNextStart = motorPulseEnd + MOTOR_REST_MS;
}

void applyStep(const Step& s) {
  if (s.freq) fgPwmTone(BUZZER_PIN, BUZZ_CH, s.freq);   // 50% square at freq
  else        fgPwmWrite(BUZZER_PIN, BUZZ_CH, 0);            // silent
}

} // namespace

namespace feedback {

void begin() {
  pinMode(MOTOR_PIN, OUTPUT);
  digitalWrite(MOTOR_PIN, LOW);
  fgPwmAttach(MOTOR_PIN, MOTOR_CH, MOTOR_FREQ, MOTOR_RES);
  fgPwmWrite(MOTOR_PIN, MOTOR_CH, 0);
  fgPwmAttach(BUZZER_PIN, BUZZ_CH, 4000, BUZZ_RES);
  fgPwmWrite(BUZZER_PIN, BUZZ_CH, 0);
  Serial.printf("Feedback: buzzer GPIO%u + haptic GPIO%u (80%% PWM, 120 ms rest)\n",
                BUZZER_PIN, MOTOR_PIN);
}

void update() {
  uint32_t now = millis();
  if (motorOn && static_cast<int32_t>(now - motorPulseEnd) >= 0) {
    fgPwmWrite(MOTOR_PIN, MOTOR_CH, 0);
    motorOn = false;
    power::noteMotor(false);
  }

  if (!active || now < stepEnd) return;
  const Step& s = active[stepIdx];
  if (s.ms == 0) {
    fgPwmWrite(BUZZER_PIN, BUZZ_CH, 0);
    active = nullptr;
    return;
  }
  applyStep(s);
  stepEnd = now + s.ms;
  stepIdx++;
}

void click()   { play(PAT_CLICK, 18); }
void confirm() { play(PAT_CONFIRM, 35); }
void back()    { play(PAT_BACK, 25); }
void chime()   { play(PAT_CHIME, 50); }
void purr()    { play(PAT_PURR, 40); }
void fanfare() { play(PAT_FANFARE, 90); }

void stop() {
  active = nullptr;
  motorOn = false;
  power::noteMotor(false);
  fgPwmWrite(BUZZER_PIN, BUZZ_CH, 0);
  fgPwmWrite(MOTOR_PIN, MOTOR_CH, 0);
  digitalWrite(BUZZER_PIN, LOW);
  digitalWrite(MOTOR_PIN, LOW);
}

void setMuted(bool m) {
  isMuted = m;
  if (m) stop();
}

bool muted() { return isMuted; }

} // namespace feedback

#else  // breadboard build: no buzzer/motor hardware — all no-ops

namespace feedback {
void begin() {}
void update() {}
void click() {}
void confirm() {}
void back() {}
void chime() {}
void purr() {}
void fanfare() {}
void stop() {}
void setMuted(bool) {}
bool muted() { return false; }
} // namespace feedback

#endif // FINAGOTCHI_PCB_V1
