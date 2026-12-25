// A crash or a button press opens the cancel window with the alarm on. A press
// inside the window cancels and nothing is sent. When the window runs out the event
// goes to the ESP32 and the alarm stays on until the button acknowledges it.
//
// A crash outranks a button alert. A tumbling rider can press the button, so a crash
// that arrives during a button alert takes it over with a fresh window.
#include "safety_fsm.hpp"

#include "app_config.hpp"

namespace {

AlertState gState = ALERT_STANDBY;
AlertSource gSource = ALERT_SOURCE_MANUAL;
uint32_t gWindowStartMs = 0;
uint32_t gTriggerMs = 0;
float gPeakG = 0.0f;

// For a moment after a crash alert was cleared, a new crash has to wait. It is held
// back, not dropped: the press may have come from a rider who is still tumbling.
bool gCoolingDown = false;
uint32_t gCooldownStartMs = 0;
bool gCrashHeldBack = false;
Impact gHeldBackCrash = {0.0f, 0};

const char *sourceName() {
  return gSource == ALERT_SOURCE_CRASH ? "CRASH" : "MANUAL";
}

void logState(const char *state) {
  Serial.print("STATE: ");
  Serial.print(sourceName());
  Serial.println(state);
}

void openWindow(AlertSource source, float peakG, uint32_t triggerMs, SetAlarmFn setAlarm) {
  gState = ALERT_PENDING;
  gSource = source;
  gPeakG = peakG;
  gTriggerMs = triggerMs;
  gWindowStartMs = millis();
  setAlarm(true);
  logState(" pending, press the button to cancel");
}

void clearAlert(SetAlarmFn setAlarm) {
  setAlarm(false);
  gState = ALERT_STANDBY;
  if (gSource == ALERT_SOURCE_CRASH) {
    gCoolingDown = true;
    gCooldownStartMs = millis();
  }
}

// Returns the crash to act on in this call, or null.
const Impact *applyCooldown(const Impact *crash) {
  if (!gCoolingDown) {
    return crash;
  }
  if (crash != nullptr) {
    gHeldBackCrash = *crash;
    gCrashHeldBack = true;
  }
  if (millis() - gCooldownStartMs < EVENT_COOLDOWN_MS) {
    return nullptr;
  }
  gCoolingDown = false;
  const bool heldBack = gCrashHeldBack;
  gCrashHeldBack = false;
  return heldBack ? &gHeldBackCrash : nullptr;
}

}  // namespace

void updateSafetyStateMachine(bool buttonPressed, const Impact *crash, float liveAccelG,
                              SetAlarmFn setAlarm, PublishFn publishEvent) {
  crash = applyCooldown(crash);

  const bool crashAlertActive = gState != ALERT_STANDBY && gSource == ALERT_SOURCE_CRASH;
  if (crash != nullptr && !crashAlertActive) {
    openWindow(ALERT_SOURCE_CRASH, crash->peakG, crash->timeMs, setAlarm);
    return;
  }

  switch (gState) {
    case ALERT_STANDBY:
      if (buttonPressed) {
        openWindow(ALERT_SOURCE_MANUAL, 0.0f, millis(), setAlarm);
      }
      break;

    case ALERT_PENDING:
      if (crash != nullptr && crash->peakG > gPeakG) {
        gPeakG = crash->peakG;
      }
      if (buttonPressed) {
        logState(" canceled, nothing sent");
        clearAlert(setAlarm);
      } else if (millis() - gWindowStartMs >= CRASH_CANCEL_WINDOW_MS) {
        gState = ALERT_CONFIRMED;
        const bool isCrash = gSource == ALERT_SOURCE_CRASH;
        publishEvent(isCrash ? "CRASH_CONFIRMED" : "MANUAL", isCrash ? gPeakG : liveAccelG,
                     gTriggerMs);
        logState(" confirmed, press the button to silence");
      }
      break;

    case ALERT_CONFIRMED:
      if (buttonPressed) {
        logState(" acknowledged");
        clearAlert(setAlarm);
      }
      break;
  }
}

AlertState getAlertState() {
  return gState;
}

AlertSource getAlertSource() {
  return gSource;
}

uint32_t getPendingRemainingMs() {
  const uint32_t elapsedMs = millis() - gWindowStartMs;
  return (gState == ALERT_PENDING && elapsedMs < CRASH_CANCEL_WINDOW_MS)
             ? CRASH_CANCEL_WINDOW_MS - elapsedMs
             : 0;
}
