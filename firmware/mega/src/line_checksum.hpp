// The two checksums that close a line. Both cover every byte before the '*'.
#pragma once

#include <stdint.h>

// NMEA sentences: "*HH", the XOR of the bytes.
uint8_t xorChecksum(const char *begin, const char *end);
bool hasValidChecksum(const char *text);

// ESP32 link: "*HHHH", CRC-16/CCITT-FALSE. An XOR misses one damaged line in 256, or any
// two flips of the same bit, and a wrong acknowledgement would cost an alert.
uint16_t crc16(const char *begin, const char *end);
bool hasValidCrc(const char *text);
