#pragma once

#include <Arduino.h>

// Coordinates are in millionths of a degree. An AVR float holds about seven
// digits, which would move a longitude like 106.840957 by up to four metres.
struct GpsFix {
  bool valid;
  int32_t latitudeE6;
  int32_t longitudeE6;
  uint32_t updatedMs;
};

struct AccelG {
  float x;
  float y;
  float z;
};

enum AlertState {
  ALERT_STANDBY,
  ALERT_PENDING,
  ALERT_CONFIRMED
};

enum AlertSource {
  ALERT_SOURCE_CRASH,
  ALERT_SOURCE_MANUAL
};
