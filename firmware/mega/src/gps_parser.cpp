// Accumulates Serial1 bytes into a line buffer and parses $GPRMC/$GNRMC only,
// holding the latest valid fix for other modules to query. A sentence without a
// matching checksum is dropped: one flipped bit can move the rider by kilometres.
#include "gps_parser.hpp"

#include <ctype.h>
#include <string.h>

#include "app_config.hpp"
#include "line_checksum.hpp"

namespace {

constexpr size_t GPS_LINE_BUFFER_SIZE = 100;
constexpr uint8_t MIN_RMC_TOKEN_COUNT = 7;
constexpr uint8_t MAX_RMC_TOKENS = 16;

char gGpsLine[GPS_LINE_BUFFER_SIZE];
size_t gGpsLinePos = 0;
GpsFix gLatestFix = {false, 0, 0, 0};

// Parses [d]ddmm.mmmmm into millionths of a degree using integers only. The field
// must match the NMEA layout exactly, so a zero latitude on the equator is accepted
// and a truncated number is not.
bool parseNmeaCoordinate(const char *text, uint8_t degreeDigits, int32_t maxDegrees,
                         int32_t &outE6) {
  constexpr uint8_t MINUTE_DECIMALS = 5;

  int32_t degrees = 0;
  int32_t minutesE5 = 0;
  for (uint8_t i = 0; i < degreeDigits + 2; i++) {
    if (!isdigit(*text)) {
      return false;
    }
    int32_t &target = (i < degreeDigits) ? degrees : minutesE5;
    target = target * 10 + (*text++ - '0');
  }
  if (minutesE5 >= 60) {
    return false;
  }

  if (*text == '.') {
    text++;
  }
  for (uint8_t i = 0; i < MINUTE_DECIMALS; i++) {
    minutesE5 *= 10;
    if (isdigit(*text)) {
      minutesE5 += *text++ - '0';
    }
  }
  while (isdigit(*text)) {
    text++;  // finer than a millionth of a degree
  }
  if (*text != '\0') {
    return false;
  }

  // One degree is 60 minutes, so 1e-5 minutes is a sixth of a millionth of a degree.
  outE6 = degrees * 1000000L + (minutesE5 + 3) / 6;
  return outE6 <= maxDegrees * 1000000L;
}

bool parseRmcLine(char *line, GpsFix &fix) {
  if (strncmp(line, "$GPRMC,", 7) != 0 && strncmp(line, "$GNRMC,", 7) != 0) {
    return false;
  }
  if (!hasValidChecksum(line + 1)) {  // the '$' is not part of the checksum
    return false;
  }

  char *tokens[MAX_RMC_TOKENS] = {nullptr};
  uint8_t count = 0;

  char *cursor = line;
  while (count < MAX_RMC_TOKENS) {
    tokens[count++] = cursor;
    char *comma = strchr(cursor, ',');
    if (comma == nullptr) {
      break;
    }
    *comma = '\0';
    cursor = comma + 1;
  }

  if (count < MIN_RMC_TOKEN_COUNT) {
    return false;
  }

  if (tokens[2][0] != 'A') {  // 'V' means the receiver has no fix
    return false;
  }

  const char latHemisphere = tokens[4][0];
  const char lonHemisphere = tokens[6][0];
  if ((latHemisphere != 'N' && latHemisphere != 'S') ||
      (lonHemisphere != 'E' && lonHemisphere != 'W')) {
    return false;
  }

  int32_t latitudeE6 = 0;
  int32_t longitudeE6 = 0;
  if (!parseNmeaCoordinate(tokens[3], 2, 90, latitudeE6) ||
      !parseNmeaCoordinate(tokens[5], 3, 180, longitudeE6)) {
    return false;
  }

  fix.valid = true;
  fix.latitudeE6 = (latHemisphere == 'S') ? -latitudeE6 : latitudeE6;
  fix.longitudeE6 = (lonHemisphere == 'W') ? -longitudeE6 : longitudeE6;
  fix.updatedMs = millis();
  return true;
}

}  // namespace

void processGpsStream() {
  while (Serial1.available() > 0) {
    const char c = static_cast<char>(Serial1.read());

    if (c == '\r') {
      continue;
    }

    if (c == '$') {
      gGpsLinePos = 0;
      gGpsLine[gGpsLinePos++] = c;
      continue;
    }

    if (c == '\n') {
      gGpsLine[gGpsLinePos] = '\0';
      parseRmcLine(gGpsLine, gLatestFix);
      gGpsLinePos = 0;
      continue;
    }

    if (gGpsLinePos < sizeof(gGpsLine) - 1) {
      gGpsLine[gGpsLinePos++] = c;
    } else {
      gGpsLinePos = 0;
    }
  }
}

bool hasFreshFix() {
  return gLatestFix.valid && (millis() - gLatestFix.updatedMs <= GPS_FIX_STALE_MS);
}

const GpsFix &getLatestFix() {
  return gLatestFix;
}
