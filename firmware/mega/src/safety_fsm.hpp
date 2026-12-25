// The alert state machine: STANDBY -> PENDING -> CONFIRMED. It takes the buzzer and
// publish actions as function pointers, so it depends on neither the buzzer nor the
// UART bridge.
#pragma once

#include <Arduino.h>

#include "crash_detector.hpp"
#include "types.hpp"

using SetAlarmFn = void (*)(bool on);
using PublishFn = void (*)(const char *type, float accelG, uint32_t triggerMs);

// Call once per loop. `crash` is null unless the detector has just reported one.
// `liveAccelG` is what a button alert reports, as it has no impact of its own.
void updateSafetyStateMachine(bool buttonPressed, const Impact *crash, float liveAccelG,
                              SetAlarmFn setAlarm, PublishFn publishEvent);

AlertState getAlertState();

// What raised the current alert. Only meaningful outside ALERT_STANDBY.
AlertSource getAlertSource();

// Milliseconds left in the cancel window, or 0 when no window is open.
uint32_t getPendingRemainingMs();
