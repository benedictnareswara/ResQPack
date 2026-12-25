// Wire format of the ESP32 link: text in, text out, no serial port. The ESP32
// parses these lines, so a change here has to be made there too.
// See docs/PROTOCOL.md.
#pragma once

#include <stddef.h>
#include <stdint.h>

struct BridgeEvent {
  uint32_t seq;
  const char *type;  // "CRASH_CONFIRMED" or "MANUAL"
  bool gpsValid;
  int32_t latitudeE6;
  int32_t longitudeE6;
  uint32_t fixAgeMs;
  float accelG;
};

// Fits the longest line, its newline and the terminator.
inline constexpr size_t BRIDGE_LINE_SIZE = 112;

// Both write a complete line with checksum and '\n', and return its length.
size_t formatEventLine(char (&line)[BRIDGE_LINE_SIZE], const BridgeEvent &event,
                       uint32_t sinceMs);
size_t formatHealthLine(char (&line)[BRIDGE_LINE_SIZE], bool sensorOk, bool gpsFix);

bool parseAckLine(const char *line, uint32_t &seq);
