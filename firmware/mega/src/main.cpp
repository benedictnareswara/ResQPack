// Entry point. Samples the accelerometer at 200 Hz, hands each sample to the crash
// detector, and passes its verdicts and the button to the safety state machine,
// which decides about the alarm and about publishing.
//
// Nothing in loop() may wait, because a late sample is a missed impact. There is no
// watchdog: the stock Mega bootloader can leave it running and reset forever.
#include <Arduino.h>
#include <math.h>

#include "app_config.hpp"
#include "bridge_link.hpp"
#include "button_input.hpp"
#include "crash_detector.hpp"
#include "gps_parser.hpp"
#include "mpu6050.hpp"
#include "safety_fsm.hpp"
#include "types.hpp"

namespace {

uint32_t gLastSampleMs = 0;
uint32_t gLastChirpMs = 0;
uint32_t gLastLogMs = 0;
AccelG gAccel = {0.0f, 0.0f, 0.0f};
float gAccelMagnitudeG = 0.0f;

void setAlarm(bool on) {
  if (on) {
    tone(BUZZER_PIN, ALARM_TONE_HZ);
  } else {
    noTone(BUZZER_PIN);
  }
}

// Returns true when the detector reports a crash.
bool sampleAccelerometer(uint32_t now, Impact &impact) {
  if (now - gLastSampleMs < MPU_SAMPLE_INTERVAL_MS) {
    return false;
  }
  gLastSampleMs = now;

  if (!sampleMpu6050(gAccel, now)) {
    if (!isMpuHealthy()) {
      gAccelMagnitudeG = 0.0f;
    }
    return false;
  }
  gAccelMagnitudeG =
      sqrtf(gAccel.x * gAccel.x + gAccel.y * gAccel.y + gAccel.z * gAccel.z);
  return updateCrashDetector(gAccel.x, gAccel.y, gAccel.z, now, impact);
}

// Tells the rider that crashes are not being detected. An alert always has the
// buzzer to itself.
void updateFaultChirp(uint32_t now) {
  if (isMpuHealthy() || getAlertState() != ALERT_STANDBY ||
      now - gLastChirpMs < FAULT_CHIRP_INTERVAL_MS) {
    return;
  }
  gLastChirpMs = now;
  tone(BUZZER_PIN, FAULT_CHIRP_HZ, FAULT_CHIRP_MS);
}

// Slow blink: running. Fast blink: no accelerometer.
void updateLed(uint32_t now) {
  digitalWrite(LED_PIN, (now / (isMpuHealthy() ? 500 : 125)) % 2);
}

void logStatus(uint32_t now) {
  constexpr int LONGEST_LINE = 90;
  if (now - gLastLogMs < LOG_INTERVAL_MS || Serial.availableForWrite() < LONGEST_LINE) {
    return;
  }
  gLastLogMs = now;

  Serial.print("ACC ");
  Serial.print(gAccel.x, 2);
  Serial.print(' ');
  Serial.print(gAccel.y, 2);
  Serial.print(' ');
  Serial.print(gAccel.z, 2);
  Serial.print(" |g| ");
  Serial.print(gAccelMagnitudeG, 2);
  Serial.print(isMpuHealthy() ? " MPU ok" : " MPU FAULT");
  Serial.print(hasFreshFix() ? " GPS fix" : " GPS --");
  if (getAlertState() == ALERT_PENDING) {
    Serial.print(" cancel_ms ");
    Serial.print(getPendingRemainingMs());
  }
  Serial.println();
}

#if ENABLE_SERIAL_TEST_COMMANDS

const char *alertStateName(AlertState state) {
  switch (state) {
    case ALERT_STANDBY:
      return "STANDBY";
    case ALERT_PENDING:
      return "PENDING";
    case ALERT_CONFIRMED:
      return "CONFIRMED";
  }
  return "";
}

void printFsmState() {
  const AlertState state = getAlertState();
  Serial.print("TEST STATE: ");
  Serial.print(alertStateName(state));
  if (state != ALERT_STANDBY) {
    Serial.print(getAlertSource() == ALERT_SOURCE_CRASH ? " CRASH" : " MANUAL");
  }
  Serial.print(" remaining_ms=");
  Serial.println(getPendingRemainingMs());
}

// Drains the console. Several 'b' characters in one read collapse into a single
// press, which is what a real button can produce.
void pollSerialTestCommands(bool &buttonPressed, bool &crashed, Impact &impact) {
  while (Serial.available() > 0) {
    switch (static_cast<char>(Serial.read())) {
      case 'c':
      case 'C':
        crashed = true;
        impact = {TEST_INJECTED_CRASH_G, millis()};
        Serial.println("TEST: injected crash");
        break;
      case 'b':
      case 'B':
        buttonPressed = true;
        Serial.println("TEST: injected button press");
        break;
      case 's':
      case 'S':
        printFsmState();
        break;
      case '\r':
      case '\n':
      case ' ':
        break;
      default:
        Serial.println("TEST: c=inject crash  b=inject button  s=print state");
        break;
    }
  }
}

#endif  // ENABLE_SERIAL_TEST_COMMANDS

}  // namespace

void setup() {
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  Serial.begin(115200);
  Serial1.begin(GPS_BAUD);
  Serial2.begin(BRIDGE_BAUD);

  initButtonInput();
  initBridgeLink();

  delay(300);  // the MPU6050 and GPS power up more slowly than the Mega
  Serial.println("ResQPack: Arduino Mega 2560 + MPU6050");
#if ENABLE_SERIAL_TEST_COMMANDS
  Serial.println("BENCH BUILD, do not wear: c=inject crash  b=inject button  s=print state");
#endif
}

void loop() {
  const uint32_t now = millis();

  processGpsStream();
  bool buttonPressed = detectButtonPressedEdge();
  Impact impact = {0.0f, 0};
  bool crashed = sampleAccelerometer(now, impact);
#if ENABLE_SERIAL_TEST_COMMANDS
  pollSerialTestCommands(buttonPressed, crashed, impact);
#endif

  updateSafetyStateMachine(buttonPressed, crashed ? &impact : nullptr, gAccelMagnitudeG,
                           setAlarm, queueBridgeEvent);
  updateBridgeLink(isMpuHealthy());
  updateFaultChirp(now);
  updateLed(now);
  logStatus(now);
}
