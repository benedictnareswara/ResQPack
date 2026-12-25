// The Mega <-> ESP32 UART wire format: line framing, checksum and field parsing.
// No Arduino dependency, so the host tests run this exact code.
// The format itself is described in docs/PROTOCOL.md.
#pragma once

#include <stddef.h>
#include <stdint.h>

static const size_t BRIDGE_LINE_SIZE = 180;
static const size_t ACK_LINE_SIZE = 20;

struct BridgeEvent {
  uint32_t seq;
  char eventType[20];
  bool valid;
  // double, because a float cannot hold a longitude to the six decimals the Mega sends.
  double lat;
  double lon;
  uint32_t ageMs;
  double accelG;
  uint32_t sinceMs;     // From the trigger to receivedMs.
  uint32_t receivedMs;  // Filled in by the caller; the parser has no clock.
  bool resendable;      // False for the old format without a checksum.
};

struct BridgeHealth {
  bool sensorOk;
  bool gpsFix;
};

enum class BridgeLineType { Invalid, Event, Health };

// On success, only the output that matches the returned type is written.
BridgeLineType parseBridgeLine(const char *line, BridgeEvent &event, BridgeHealth &health);

// Writes "ACK,<seq>*HH\n". `out` must hold ACK_LINE_SIZE bytes.
void formatAck(uint32_t seq, char *out);

// Collects UART bytes into lines. A line that is too long or contains a byte that
// cannot be text is dropped whole, up to its newline, so its tail is never mistaken
// for a new line.
class BridgeLineReader {
 public:
  // True when `c` completed a line, which line() then returns until the next push().
  bool push(char c);
  const char *line() const { return buffer_; }

 private:
  char buffer_[BRIDGE_LINE_SIZE] = {0};
  size_t length_ = 0;
  bool discarding_ = false;
};
