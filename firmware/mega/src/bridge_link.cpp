#include "bridge_link.hpp"

#include <avr/eeprom.h>
#include <string.h>

#include "app_config.hpp"
#include "bridge_protocol.hpp"
#include "gps_parser.hpp"

namespace {

// Lines are only sent when they fit in the transmit buffer. With the core's default
// of 64 bytes an event never would.
static_assert(SERIAL_TX_BUFFER_SIZE > BRIDGE_LINE_SIZE, "see build_flags in platformio.ini");

struct OutboxSlot {
  BridgeEvent event;
  uint32_t triggerMs;
  uint32_t lastSentMs;
  uint8_t attempts;  // stops counting at FAST_SEND_ATTEMPTS
};

OutboxSlot gOutbox[OUTBOX_SLOTS];  // oldest first
uint8_t gOutboxCount = 0;

uint16_t gBootCount = 0;
uint16_t gEventCount = 0;

char gAckLine[24];
uint8_t gAckLength = 0;

bool gHealthSent = false;
bool gHealthSensorOk = false;
uint32_t gHealthSentMs = 0;

void removeSlot(uint8_t index) {
  gOutboxCount--;
  memmove(&gOutbox[index], &gOutbox[index + 1],
          (gOutboxCount - index) * sizeof(OutboxSlot));
}

bool isCrash(const char *type) {
  return strcmp(type, "MANUAL") != 0;
}

// A full outbox gives up the oldest button alert, and an unsent crash only for a newer
// crash. Returns false when `type` is what has to give way.
bool makeRoomFor(const char *type) {
  if (gOutboxCount < OUTBOX_SLOTS) {
    return true;
  }
  Serial.println("ESP outbox full, one event dropped");
  for (uint8_t i = 0; i < gOutboxCount; i++) {
    if (!isCrash(gOutbox[i].event.type)) {
      removeSlot(i);
      return true;
    }
  }
  if (!isCrash(type)) {
    return false;
  }
  removeSlot(0);
  return true;
}

bool sendLine(const char *line, size_t length) {
  if (Serial2.availableForWrite() < static_cast<int>(length)) {
    return false;
  }
  Serial2.write(reinterpret_cast<const uint8_t *>(line), length);
  return true;
}

void handleAck(uint32_t seq) {
  for (uint8_t i = 0; i < gOutboxCount; i++) {
    if (gOutbox[i].event.seq == seq) {
      removeSlot(i);
      Serial.print("ESP ACK seq=");
      Serial.println(seq);
      return;
    }
  }
}

void readAcks() {
  while (Serial2.available() > 0) {
    const char c = static_cast<char>(Serial2.read());
    if (c == '\r') {
      continue;
    }
    if (c != '\n') {
      // An overlong line is cut short, and then fails its checksum.
      if (gAckLength < sizeof(gAckLine) - 1) {
        gAckLine[gAckLength++] = c;
      }
      continue;
    }
    gAckLine[gAckLength] = '\0';
    gAckLength = 0;
    uint32_t seq = 0;
    if (parseAckLine(gAckLine, seq)) {
      handleAck(seq);
    }
  }
}

void sendDueEvent() {
  const uint32_t now = millis();
  for (uint8_t i = 0; i < gOutboxCount; i++) {
    OutboxSlot &slot = gOutbox[i];
    const uint32_t interval =
        slot.attempts < FAST_SEND_ATTEMPTS ? FAST_RESEND_INTERVAL_MS : SLOW_RESEND_INTERVAL_MS;
    if (slot.attempts > 0 && now - slot.lastSentMs < interval) {
      continue;
    }

    char line[BRIDGE_LINE_SIZE];
    if (!sendLine(line, formatEventLine(line, slot.event, now - slot.triggerMs))) {
      return;
    }
    slot.lastSentMs = now;
    if (slot.attempts < FAST_SEND_ATTEMPTS) {
      slot.attempts++;
    }
    Serial.print("ESP TX seq=");
    Serial.println(slot.event.seq);
    return;  // one line per loop keeps the accelerometer on time
  }
}

void sendHealth(bool sensorOk) {
  const uint32_t now = millis();
  if (gHealthSent && sensorOk == gHealthSensorOk && now - gHealthSentMs < HEALTH_INTERVAL_MS) {
    return;
  }
  char line[BRIDGE_LINE_SIZE];
  if (sendLine(line, formatHealthLine(line, sensorOk, hasFreshFix()))) {
    gHealthSent = true;
    gHealthSensorOk = sensorOk;
    gHealthSentMs = now;
  }
}

}  // namespace

void initBridgeLink() {
  uint16_t *const address = reinterpret_cast<uint16_t *>(BOOT_COUNT_EEPROM_ADDRESS);
  const uint16_t stored = eeprom_read_word(address);
  gBootCount = (stored == 0xFFFF) ? 1 : stored + 1;  // erased EEPROM reads 0xFFFF
  eeprom_update_word(address, gBootCount);
}

void queueBridgeEvent(const char *type, float accelG, uint32_t triggerMs) {
  if (!makeRoomFor(type)) {
    return;
  }

  const GpsFix &fix = getLatestFix();
  const bool freshFix = hasFreshFix();
  gEventCount++;

  OutboxSlot &slot = gOutbox[gOutboxCount++];
  slot.event = {static_cast<uint32_t>(gBootCount) << 16 | gEventCount,
                type,
                freshFix,
                fix.latitudeE6,
                fix.longitudeE6,
                freshFix ? millis() - fix.updatedMs : 0,
                accelG};
  slot.triggerMs = triggerMs;
  slot.lastSentMs = 0;
  slot.attempts = 0;
}

void updateBridgeLink(bool sensorOk) {
  readAcks();
  sendDueEvent();
  sendHealth(sensorOk);
}
