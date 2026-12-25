// Builds lines as the Mega sends them, with a checksum computed apart from the firmware's.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

inline std::string withChecksum(const std::string &body) {
  unsigned checksum = 0;
  for (const char c : body) {
    checksum ^= static_cast<unsigned char>(c);
  }
  char tail[8];
  std::snprintf(tail, sizeof(tail), "*%02X", checksum & 0xFF);
  return body + tail;
}

inline std::string eventLine(uint32_t seq, uint32_t sinceMs, const std::string &type = "CRASH_CONFIRMED") {
  return withChecksum("EVT," + std::to_string(seq) + "," + type + ",1,-6.248718,106.840957,842,0.00,7.214," +
                      std::to_string(sinceMs));
}
