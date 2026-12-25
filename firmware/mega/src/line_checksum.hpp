// The checksum shared by NMEA sentences and the ESP32 link: "*HH" at the end of the
// line, HH being the XOR of the bytes before it as two uppercase hex digits.
#pragma once

#include <stdint.h>

uint8_t xorChecksum(const char *begin, const char *end);

// True if `text` ends in a '*HH' that matches everything before it.
bool hasValidChecksum(const char *text);
