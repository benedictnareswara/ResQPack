// Builds lines as the Mega sends them, with a checksum computed apart from the firmware's.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

inline std::string withChecksum(const std::string &body) {
  unsigned crc = 0xFFFF;
  for (const char c : body) {
    for (int bit = 7; bit >= 0; bit--) {
      const unsigned feedback = (crc >> 15 ^ static_cast<unsigned>(c) >> bit) & 1;
      crc = (crc << 1 & 0xFFFF) ^ (feedback ? 0x1021 : 0);
    }
  }
  char tail[8];
  std::snprintf(tail, sizeof(tail), "*%04X", crc);
  return body + tail;
}

inline std::string eventLine(uint32_t seq, uint32_t sinceMs, const std::string &type = "CRASH_CONFIRMED") {
  return withChecksum("EVT," + std::to_string(seq) + "," + type + ",1,-6.248718,106.840957,842,0.00,7.214," +
                      std::to_string(sinceMs));
}
