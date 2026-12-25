#include "payload.hpp"

#include <stdio.h>

uint64_t triggerEpochMs(const BridgeEvent &event, uint32_t nowMs, uint64_t nowEpochMs) {
  if (nowEpochMs < MIN_VALID_EPOCH_MS) {
    return 0;
  }
  const uint32_t heldMs = nowMs - event.receivedMs;
  return nowEpochMs - heldMs - event.sinceMs;
}

void buildEventJson(const char *deviceId, const BridgeEvent &event, uint64_t tsMs, char *json, size_t size) {
  // received_ms is the device's own monotonic clock. It is the only usable ordering
  // signal before NTP syncs, when ts_ms is still 0.
  snprintf(json,
           size,
           "{\"device\":\"%s\",\"seq\":%lu,\"event\":\"%s\",\"valid\":%d,\"lat\":%.6f,\"lon\":%.6f,"
           "\"ts_ms\":%llu,\"received_ms\":%lu,\"age_ms\":%lu,\"accel_g\":%.3f}",
           deviceId,
           static_cast<unsigned long>(event.seq),
           event.eventType,
           event.valid ? 1 : 0,
           event.lat,
           event.lon,
           static_cast<unsigned long long>(tsMs),
           static_cast<unsigned long>(event.receivedMs),
           static_cast<unsigned long>(event.ageMs),
           event.accelG);
}

void buildStatusJson(const char *deviceId, const GatewayStatus &status, char *json, size_t size) {
  snprintf(json,
           size,
           "{\"device\":\"%s\",\"online\":1,\"wifi\":%d,\"queue\":%u,\"dropped\":%lu,\"uptime_ms\":%lu,"
           "\"mega\":%d,\"sensor\":%d,\"gps\":%d}",
           deviceId,
           status.wifi ? 1 : 0,
           static_cast<unsigned int>(status.queued),
           static_cast<unsigned long>(status.dropped),
           static_cast<unsigned long>(status.uptimeMs),
           status.mega ? 1 : 0,
           status.sensor ? 1 : 0,
           status.gps ? 1 : 0);
}
