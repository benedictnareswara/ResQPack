#include <Arduino.h>
#include <MQTT.h>
#include <WiFi.h>
#include <sys/time.h>

#include "bridge_line.hpp"
#include "event_queue.hpp"
#include "payload.hpp"

// UART link: Mega Serial2 <-> ESP32 Serial2.
static const int BRIDGE_RX_PIN = 16;
static const int BRIDGE_TX_PIN = 17;
static const uint32_t BRIDGE_BAUD = 115200;
// loop() can be stuck for about 23 s in one MQTT connect: 15 s for DNS, 3 s for TCP and
// MQTT_TIMEOUT_MS for the broker's reply. The Mega sends at most some 6 KB in that time:
// alerts are at least 5 s apart, so only a few are in their once-a-second phase.
static const size_t BRIDGE_RX_BUFFER_SIZE = 8192;
// The Mega reports its health every 10 s, so this allows two lost lines.
static const uint32_t MEGA_SILENT_MS = 30000;

// The WiFi driver reconnects by itself. This is only for when it has given up, so it
// must be long enough not to cut off a connection attempt that is still in progress.
static const uint32_t WIFI_RETRY_MS = 30000;
static const uint32_t MQTT_RETRY_MS = 4000;
// The library's default is 1 s. A slow mobile link would miss that, and each miss closes
// the connection and publishes the same event again.
static const int MQTT_TIMEOUT_MS = 5000;
// The broker declares the device dead after 1.5 times this.
static const int MQTT_KEEPALIVE_S = 20;
static const uint32_t HEARTBEAT_MS = 30000;
static const uint32_t NTP_RETRY_MS = 5000;

// This gateway deliberately has no fallback coordinate. Coordinates are forwarded
// exactly as the Mega sent them: the last known fix when one has gone stale, or 0,0
// when the device has never had one. `valid == 0` is the signal that the position is
// not a measurement, and choosing what to show instead is the dashboard's job — it
// can be changed there at runtime rather than requiring a reflash. Do not reintroduce
// a substitution here; two owners of the same decision is how they drift apart.

#ifndef WIFI_SSID
#define WIFI_SSID "YOUR_WIFI_SSID"
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#endif

#ifndef MQTT_BROKER
#define MQTT_BROKER "broker.hivemq.com"
#endif

#ifndef MQTT_PORT
#define MQTT_PORT 1883
#endif

#ifndef MQTT_USERNAME
#define MQTT_USERNAME ""
#endif

#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif

#ifndef DEVICE_ID
#define DEVICE_ID "resqpack-esp32-01"
#endif

constexpr bool isPlainId(const char *id) {
  return *id == '\0' || (((*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z') || (*id >= '0' && *id <= '9') ||
                          *id == '-' || *id == '_') &&
                         isPlainId(id + 1));
}
static_assert(sizeof(DEVICE_ID) > 1 && sizeof(DEVICE_ID) - 1 <= MAX_DEVICE_ID_LENGTH && isPlainId(DEVICE_ID),
              "DEVICE_ID must be 1 to 32 letters, digits, '-' or '_'");

WiFiClient gNetClient;
MQTTClient gMqttClient(1024);

BridgeLineReader gBridgeReader;
EventQueue gEventQueue;

// What the Mega last said about itself. All false while it is silent.
bool gMegaAlive = false;
BridgeHealth gHealth = {false, false};
uint32_t gLastMegaLineMs = 0;

// The values in the last status the broker confirmed.
bool gReportedMegaAlive = false;
bool gReportedSensorOk = false;
bool gReportedGpsFix = false;

uint32_t gLastWiFiAttemptMs = 0;
uint32_t gLastMqttAttemptMs = 0;
uint32_t gLastStatusMs = 0;
uint32_t gLastNtpLogMs = 0;
bool gNtpConfigured = false;
bool gNtpSynced = false;

char gEventTopic[96];
char gStatusTopic[96];
char gWillPayload[96];
char gClientId[MAX_DEVICE_ID_LENGTH + 8];

void buildNames() {
  snprintf(gEventTopic, sizeof(gEventTopic), "resqpack/v1/devices/%s/events", DEVICE_ID);
  snprintf(gStatusTopic, sizeof(gStatusTopic), "resqpack/v1/devices/%s/status", DEVICE_ID);
  snprintf(gWillPayload, sizeof(gWillPayload), "{\"device\":\"%s\",\"online\":0}", DEVICE_ID);

  // A broker allows one connection per client id, so two boards that both kept the
  // default DEVICE_ID would keep disconnecting each other. The first three bytes of
  // the MAC are Espressif's own; only the last three, here the high ones, are unique.
  const uint32_t chipId = static_cast<uint32_t>(ESP.getEfuseMac() >> 24) & 0xFFFFFF;
  snprintf(gClientId, sizeof(gClientId), "%s-%06lx", DEVICE_ID, static_cast<unsigned long>(chipId));
}

uint64_t epochMs() {
  struct timeval now;
  gettimeofday(&now, nullptr);
  return static_cast<uint64_t>(now.tv_sec) * 1000ULL + static_cast<uint64_t>(now.tv_usec) / 1000ULL;
}

void printEvent(const BridgeEvent &event, const char *prefix) {
  Serial.print(prefix);
  Serial.print(" seq=");
  Serial.print(event.seq);
  Serial.print(" type=");
  Serial.print(event.eventType);
  Serial.print(" valid=");
  Serial.print(event.valid ? 1 : 0);
  Serial.print(" lat=");
  Serial.print(event.lat, 6);
  Serial.print(" lon=");
  Serial.print(event.lon, 6);
  Serial.print(" ageMs=");
  Serial.print(event.ageMs);
  Serial.print(" accelG=");
  Serial.print(event.accelG, 3);
  Serial.print(" sinceMs=");
  Serial.println(event.sinceMs);
}

void sendAck(uint32_t seq) {
  char line[ACK_LINE_SIZE];
  formatAck(seq, line);
  Serial2.print(line);
}

void handleEvent(BridgeEvent &event) {
  event.receivedMs = millis();
  switch (gEventQueue.add(event)) {
    case EnqueueResult::Queued:
      printEvent(event, "RX");
      break;
    case EnqueueResult::AlreadyQueued:
      break;
    case EnqueueResult::AlreadyPublished:
      // The Mega is still sending it, so the first ACK got lost.
      sendAck(event.seq);
      break;
  }
}

void readBridge() {
  while (Serial2.available() > 0) {
    if (!gBridgeReader.push(static_cast<char>(Serial2.read()))) {
      continue;
    }

    BridgeEvent event;
    BridgeHealth health;
    const BridgeLineType type = parseBridgeLine(gBridgeReader.line(), event, health);
    if (type == BridgeLineType::Invalid) {
      Serial.print("Unknown or invalid bridge line: ");
      Serial.println(gBridgeReader.line());
      continue;
    }

    gMegaAlive = true;
    gLastMegaLineMs = millis();
    if (type == BridgeLineType::Event) {
      handleEvent(event);
    } else {
      gHealth = health;
    }
  }
}

void checkMegaSilence() {
  const uint32_t nowMs = millis();
  if (gMegaAlive && nowMs - gLastMegaLineMs > MEGA_SILENT_MS) {
    gMegaAlive = false;
    gHealth.sensorOk = false;
    gHealth.gpsFix = false;
    Serial.println("Mega: silent");
  }
}

void ensureWiFiConnected() {
  const uint32_t nowMs = millis();
  if (WiFi.status() == WL_CONNECTED) {
    // Counts the retry time from the moment the link drops.
    gLastWiFiAttemptMs = nowMs;
    return;
  }

  if (nowMs - gLastWiFiAttemptMs < WIFI_RETRY_MS) {
    return;
  }
  gLastWiFiAttemptMs = nowMs;

  Serial.println("WiFi: still down, starting over");
  WiFi.disconnect();
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void ensureTimeSynced() {
  if (gNtpSynced || WiFi.status() != WL_CONNECTED) {
    return;
  }

  const uint32_t nowMs = millis();
  if (!gNtpConfigured) {
    configTime(0, 0, "pool.ntp.org", "time.google.com");
    gNtpConfigured = true;
    gLastNtpLogMs = nowMs;
    Serial.println("NTP: configuration requested");
  }

  if (epochMs() >= MIN_VALID_EPOCH_MS) {
    gNtpSynced = true;
    Serial.println("NTP: synced");
    return;
  }

  if (nowMs - gLastNtpLogMs >= NTP_RETRY_MS) {
    gLastNtpLogMs = nowMs;
    Serial.println("NTP: waiting for valid time...");
  }
}

bool isOnline() {
  return WiFi.status() == WL_CONNECTED && gMqttClient.connected();
}

// Always retained, so a dashboard that loads later learns the device's state at once.
void publishStatus() {
  GatewayStatus status;
  status.wifi = WiFi.status() == WL_CONNECTED;
  status.queued = gEventQueue.size();
  status.dropped = gEventQueue.dropped();
  status.uptimeMs = millis();
  status.mega = gMegaAlive;
  status.sensor = gHealth.sensorOk;
  status.gps = gHealth.gpsFix;

  char payload[STATUS_JSON_SIZE];
  buildStatusJson(DEVICE_ID, status, payload, sizeof(payload));
  if (!gMqttClient.publish(gStatusTopic, payload, true, 1)) {
    // The library closed the connection. The next one starts with a fresh status.
    Serial.println("MQTT: status publish failed");
    return;
  }
  gLastStatusMs = millis();
  gReportedMegaAlive = status.mega;
  gReportedSensorOk = status.sensor;
  gReportedGpsFix = status.gps;
}

void ensureMqttConnected() {
  if (WiFi.status() != WL_CONNECTED || gMqttClient.connected()) {
    return;
  }

  const uint32_t nowMs = millis();
  if (nowMs - gLastMqttAttemptMs < MQTT_RETRY_MS) {
    return;
  }

  Serial.println("MQTT: attempting connect...");
  const bool connected = gMqttClient.connect(gClientId, MQTT_USERNAME, MQTT_PASSWORD);
  // Taken after the call: a failed attempt can last longer than the retry time.
  gLastMqttAttemptMs = millis();
  if (!connected) {
    Serial.println("MQTT: connect failed");
    return;
  }

  Serial.println("MQTT: connected");
  publishStatus();
}

void publishQueuedEvent() {
  const BridgeEvent *event = gEventQueue.front();
  if (event == nullptr || !isOnline()) {
    return;
  }

  const uint64_t tsMs = triggerEpochMs(*event, millis(), epochMs());
  char payload[EVENT_JSON_SIZE];
  buildEventJson(DEVICE_ID, *event, tsMs, payload, sizeof(payload));
  Serial.print("MQTT payload: ");
  Serial.println(payload);

  // Retained: a dashboard opened after the crash still receives the latest incident.
  // At QoS 1 publish() waits for the broker, so true means the broker has the event.
  if (!gMqttClient.publish(gEventTopic, payload, true, 1)) {
    Serial.println("MQTT: publish failed, will retry");
    return;
  }

  printEvent(*event, "MQTT published");
  // Only here may the Mega forget the event. Until then a reset of this board loses
  // nothing, because the Mega keeps sending it.
  sendAck(event->seq);
  gEventQueue.markFrontPublished();
}

void publishStatusWhenDue() {
  if (!isOnline()) {
    return;
  }
  const uint32_t nowMs = millis();
  const bool changed = gMegaAlive != gReportedMegaAlive || gHealth.sensorOk != gReportedSensorOk ||
                       gHealth.gpsFix != gReportedGpsFix;
  if (changed || nowMs - gLastStatusMs >= HEARTBEAT_MS) {
    publishStatus();
  }
}

void setup() {
  Serial.begin(115200);
  Serial2.setRxBufferSize(BRIDGE_RX_BUFFER_SIZE);  // Has no effect after begin().
  Serial2.begin(BRIDGE_BAUD, SERIAL_8N1, BRIDGE_RX_PIN, BRIDGE_TX_PIN);

  buildNames();

  gMqttClient.begin(MQTT_BROKER, MQTT_PORT, gNetClient);
  gMqttClient.setOptions(MQTT_KEEPALIVE_S, true, MQTT_TIMEOUT_MS);

  // Must be registered before any connect(). The broker publishes this on our behalf
  // if we drop off without a clean disconnect, which is how the dashboard learns a
  // device died rather than simply going quiet.
  gMqttClient.setWill(gStatusTopic, gWillPayload, true, 1);

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  gLastWiFiAttemptMs = millis();

  Serial.println("ESP32 bridge MQTT gateway ready");
  Serial.print("Event topic:  ");
  Serial.println(gEventTopic);
  Serial.print("Status topic: ");
  Serial.println(gStatusTopic);
  Serial.print("Client id:    ");
  Serial.println(gClientId);
}

void loop() {
  readBridge();
  checkMegaSilence();
  ensureWiFiConnected();
  ensureTimeSynced();
  gMqttClient.loop();
  ensureMqttConnected();
  publishQueuedEvent();
  publishStatusWhenDue();
}
