// Coordinates and acceleration are printed from integers: avr-libc's printf has no
// %f, and an AVR float cannot hold a longitude to six decimals.
#include "bridge_protocol.hpp"

#include <stdio.h>
#include <string.h>

#include "line_checksum.hpp"

namespace {

struct SplitDegrees {
  const char *sign;
  long whole;
  long millionths;
};

SplitDegrees splitDegrees(int32_t valueE6) {
  const int32_t magnitude = valueE6 < 0 ? -valueE6 : valueE6;
  return {valueE6 < 0 ? "-" : "", static_cast<long>(magnitude / 1000000),
          static_cast<long>(magnitude % 1000000)};
}

size_t closeLine(char (&line)[BRIDGE_LINE_SIZE], int length) {
  const uint8_t checksum = xorChecksum(line, line + length);
  return length + snprintf(line + length, sizeof(line) - length, "*%02X\n", checksum);
}

}  // namespace

size_t formatEventLine(char (&line)[BRIDGE_LINE_SIZE], const BridgeEvent &event,
                       uint32_t sinceMs) {
  const SplitDegrees lat = splitDegrees(event.latitudeE6);
  const SplitDegrees lon = splitDegrees(event.longitudeE6);
  const unsigned long accelMilliG = static_cast<unsigned long>(event.accelG * 1000.0f + 0.5f);

  // The tilt field is part of the format but has never been measured.
  const int length = snprintf(
      line, sizeof(line), "EVT,%lu,%s,%d,%s%ld.%06ld,%s%ld.%06ld,%lu,0.00,%lu.%03lu,%lu",
      static_cast<unsigned long>(event.seq), event.type, event.gpsValid ? 1 : 0, lat.sign,
      lat.whole, lat.millionths, lon.sign, lon.whole, lon.millionths,
      static_cast<unsigned long>(event.fixAgeMs), accelMilliG / 1000, accelMilliG % 1000,
      static_cast<unsigned long>(sinceMs));
  return closeLine(line, length);
}

size_t formatHealthLine(char (&line)[BRIDGE_LINE_SIZE], bool sensorOk, bool gpsFix) {
  return closeLine(line, snprintf(line, sizeof(line), "HLT,%d,%d", sensorOk ? 1 : 0,
                                  gpsFix ? 1 : 0));
}

bool parseAckLine(const char *line, uint32_t &seq) {
  if (strncmp(line, "ACK,", 4) != 0 || !hasValidChecksum(line)) {
    return false;
  }

  const char *digit = line + 4;
  uint32_t value = 0;
  if (*digit == '*') {
    return false;
  }
  for (; *digit != '*'; digit++) {
    if (*digit < '0' || *digit > '9') {
      return false;
    }
    const uint8_t next = *digit - '0';
    if (value > (UINT32_MAX - next) / 10) {
      return false;
    }
    value = value * 10 + next;
  }
  seq = value;
  return true;
}
