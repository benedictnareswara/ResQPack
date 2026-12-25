// The JSON published over MQTT. See docs/PROTOCOL.md. No Arduino dependency.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "bridge_line.hpp"

// The device id goes into topics and JSON unescaped, so both its length and its
// characters are limited; main.cpp checks them at compile time. With that, the longest
// possible payload fits these sizes and nothing is ever cut off. The tests check it.
static const size_t MAX_DEVICE_ID_LENGTH = 32;
static const size_t EVENT_JSON_SIZE = 420;
static const size_t STATUS_JSON_SIZE = 256;

static const uint64_t MIN_VALID_EPOCH_MS = 1700000000000ULL;

struct GatewayStatus {
  bool wifi;
  size_t queued;
  uint32_t dropped;
  uint32_t uptimeMs;
  bool mega;
  bool sensor;
  bool gps;
};

// Wall-clock time of the crash or button press, however long ago it was received.
// Returns 0 while the clock is not synced.
uint64_t triggerEpochMs(const BridgeEvent &event, uint32_t nowMs, uint64_t nowEpochMs);

void buildEventJson(const char *deviceId, const BridgeEvent &event, uint64_t tsMs, char *json, size_t size);
void buildStatusJson(const char *deviceId, const GatewayStatus &status, char *json, size_t size);
