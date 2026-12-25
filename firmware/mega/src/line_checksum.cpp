#include "line_checksum.hpp"

#include <string.h>

namespace {

// Returns 0-15, or 255 for anything that is not an uppercase hex digit.
uint8_t hexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return 255;
}

}  // namespace

uint8_t xorChecksum(const char *begin, const char *end) {
  uint8_t checksum = 0;
  while (begin < end) {
    checksum ^= static_cast<uint8_t>(*begin++);
  }
  return checksum;
}

bool hasValidChecksum(const char *text) {
  const char *star = strchr(text, '*');
  if (star == nullptr || strlen(star) != 3) {
    return false;
  }
  const uint8_t high = hexValue(star[1]);
  const uint8_t low = hexValue(star[2]);
  return high < 16 && low < 16 && xorChecksum(text, star) == (high << 4 | low);
}
