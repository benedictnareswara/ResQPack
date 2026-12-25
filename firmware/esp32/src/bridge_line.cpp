#include "bridge_line.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

const size_t LEGACY_EVENT_FIELDS = 9;
const size_t EVENT_FIELDS = 10;
const size_t HEALTH_FIELDS = 3;
const size_t MAX_DECIMAL_LENGTH = 20;

uint8_t checksumOf(const char *text) {
  uint8_t checksum = 0;
  while (*text != '\0') {
    checksum ^= static_cast<uint8_t>(*text++);
  }
  return checksum;
}

int hexDigit(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

bool checksumMatches(const char *body, const char *hex) {
  if (strlen(hex) != 2) {
    return false;
  }
  const int high = hexDigit(hex[0]);
  const int low = hexDigit(hex[1]);
  return high >= 0 && low >= 0 && checksumOf(body) == high * 16 + low;
}

// Splits in place and keeps empty fields, which strtok would skip over. Returns the
// real field count even when it is larger than `capacity`.
size_t splitFields(char *text, char *fields[], size_t capacity) {
  size_t count = 0;
  char *field = text;
  while (field != nullptr) {
    char *comma = strchr(field, ',');
    if (comma != nullptr) {
      *comma++ = '\0';
    }
    if (count < capacity) {
      fields[count] = field;
    }
    count++;
    field = comma;
  }
  return count;
}

// strtoul and atof turn junk into 0, and 0,0 is a real place on the map. The parsers
// below accept only the plain numbers that the Mega's Serial.print produces.
bool parseFlag(const char *text, bool &out) {
  if (strcmp(text, "0") != 0 && strcmp(text, "1") != 0) {
    return false;
  }
  out = text[0] == '1';
  return true;
}

bool parseUint32(const char *text, uint32_t &out) {
  const size_t digits = strspn(text, "0123456789");
  if (digits == 0 || digits > 10 || text[digits] != '\0') {
    return false;
  }
  const unsigned long long value = strtoull(text, nullptr, 10);
  if (value > UINT32_MAX) {
    return false;
  }
  out = static_cast<uint32_t>(value);
  return true;
}

bool parseDecimal(const char *text, double &out) {
  if (strlen(text) > MAX_DECIMAL_LENGTH) {
    return false;
  }
  const char *cursor = text[0] == '-' ? text + 1 : text;
  const size_t whole = strspn(cursor, "0123456789");
  if (whole == 0) {
    return false;
  }
  cursor += whole;
  if (*cursor == '.') {
    cursor++;
    const size_t fraction = strspn(cursor, "0123456789");
    if (fraction == 0) {
      return false;
    }
    cursor += fraction;
  }
  if (*cursor != '\0') {
    return false;
  }
  out = strtod(text, nullptr);
  return true;
}

bool isAcceptedEventType(const char *eventType) {
  return strcmp(eventType, "MANUAL") == 0 || strcmp(eventType, "CRASH_CONFIRMED") == 0;
}

bool isOnEarth(double lat, double lon) {
  return lat >= -90.0 && lat <= 90.0 && lon >= -180.0 && lon <= 180.0;
}

bool parseEvent(char *fields[], bool hasChecksum, BridgeEvent &out) {
  BridgeEvent event = BridgeEvent();
  double tiltDeg = 0.0;  // Always 0 on the wire. Checked for form, then ignored.

  if (!parseUint32(fields[1], event.seq) || !isAcceptedEventType(fields[2]) ||
      !parseFlag(fields[3], event.valid) || !parseDecimal(fields[4], event.lat) ||
      !parseDecimal(fields[5], event.lon) || !parseUint32(fields[6], event.ageMs) ||
      !parseDecimal(fields[7], tiltDeg) || !parseDecimal(fields[8], event.accelG)) {
    return false;
  }
  if (hasChecksum && !parseUint32(fields[9], event.sinceMs)) {
    return false;
  }

  // A garbled GPS sentence must not cost the rider the alert. The coordinates go on
  // as received, but no longer marked as a measurement.
  if (!isOnEarth(event.lat, event.lon)) {
    event.valid = false;
  }

  strcpy(event.eventType, fields[2]);  // Fits: it is one of the accepted names.
  event.resendable = hasChecksum;
  out = event;
  return true;
}

}  // namespace

BridgeLineType parseBridgeLine(const char *line, BridgeEvent &event, BridgeHealth &health) {
  char text[BRIDGE_LINE_SIZE];
  if (strlen(line) >= sizeof(text)) {
    return BridgeLineType::Invalid;
  }
  strcpy(text, line);

  char *star = strchr(text, '*');
  const bool hasChecksum = star != nullptr;
  if (hasChecksum) {
    *star = '\0';
    if (!checksumMatches(text, star + 1)) {
      return BridgeLineType::Invalid;
    }
  }

  char *fields[EVENT_FIELDS];
  const size_t count = splitFields(text, fields, EVENT_FIELDS);

  if (strcmp(fields[0], "EVT") == 0 && count == (hasChecksum ? EVENT_FIELDS : LEGACY_EVENT_FIELDS)) {
    return parseEvent(fields, hasChecksum, event) ? BridgeLineType::Event : BridgeLineType::Invalid;
  }

  if (strcmp(fields[0], "HLT") == 0 && hasChecksum && count == HEALTH_FIELDS) {
    BridgeHealth parsed = BridgeHealth();
    if (parseFlag(fields[1], parsed.sensorOk) && parseFlag(fields[2], parsed.gpsFix)) {
      health = parsed;
      return BridgeLineType::Health;
    }
  }

  return BridgeLineType::Invalid;
}

void formatAck(uint32_t seq, char *out) {
  char body[ACK_LINE_SIZE];
  snprintf(body, sizeof(body), "ACK,%lu", static_cast<unsigned long>(seq));
  snprintf(out, ACK_LINE_SIZE, "%.14s*%02X\n", body, static_cast<unsigned int>(checksumOf(body)));
}

bool BridgeLineReader::push(char c) {
  if (c == '\n') {
    const bool complete = !discarding_ && length_ > 0;
    buffer_[length_] = '\0';
    length_ = 0;
    discarding_ = false;
    return complete;
  }

  if (c == '\r' || discarding_) {
    return false;
  }

  if (c < ' ' || c > '~' || length_ == sizeof(buffer_) - 1) {
    discarding_ = true;
    return false;
  }

  buffer_[length_++] = c;
  return false;
}
