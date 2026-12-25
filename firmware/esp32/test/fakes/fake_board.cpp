#include "fake_board.hpp"

#include "Arduino.h"
#include "MQTT.h"
#include "WiFi.h"
#include <sys/time.h>

FakeBoard gBoard;
FakeSerial Serial;
FakeSerial2 Serial2;
FakeEsp ESP;
FakeWiFi WiFi;

void FakeBoard::advance(uint64_t ms) {
  clockMs += ms;
  while (!megaSends.empty() && megaSends.front().atMs <= clockMs) {
    for (const char c : megaSends.front().text) {
      if (uart.size() < uartCapacity) {
        uart.push_back(c);
      } else {
        uartLostBytes++;
      }
    }
    megaSends.pop_front();
  }
}

uint32_t millis() { return static_cast<uint32_t>(gBoard.clockMs); }

void configTime(long, int, const char *, const char *, const char *) { gBoard.ntpRequested = true; }

int fakeGettimeofday(struct timeval *now, void *) {
  // An ESP32 without NTP counts from 1970.
  const bool synced = gBoard.ntpRequested && gBoard.bootEpochMs != 0;
  const uint64_t ms = (synced ? gBoard.bootEpochMs : 0) + gBoard.clockMs;
  now->tv_sec = static_cast<time_t>(ms / 1000);
  now->tv_usec = static_cast<suseconds_t>(ms % 1000 * 1000);
  return 0;
}

size_t FakeSerial2::setRxBufferSize(size_t size) {
  if (begun_) {
    return 0;
  }
  gBoard.uartCapacity = size;
  return size;
}

int FakeSerial2::read() {
  if (gBoard.uart.empty()) {
    return -1;
  }
  const char c = gBoard.uart.front();
  gBoard.uart.pop_front();
  return static_cast<unsigned char>(c);
}

int FakeSerial2::available() { return static_cast<int>(gBoard.uart.size()); }
void FakeSerial2::print(const char *text) { gBoard.toMega += text; }

int FakeWiFi::status() { return gBoard.wifiUp && begun_ ? WL_CONNECTED : WL_DISCONNECTED; }

void FakeWiFi::begin(const char *, const char *) {
  begun_ = true;
  gBoard.wifiBeginsMs.push_back(gBoard.clockMs);
}

void MQTTClient::setOptions(int keepAlive, bool, int timeout) {
  gBoard.keepAliveS = keepAlive;
  gBoard.publishTimeoutMs = timeout;
}

void MQTTClient::setWill(const char topic[], const char payload[], bool retained, int) {
  gBoard.willTopic = topic;
  gBoard.willPayload = payload;
  gBoard.willRetained = retained;
}

// As in the real client, a lost network is noticed only by a call that fails.
bool MQTTClient::connected() { return connected_; }

bool MQTTClient::connect(const char clientId[], const char *, const char *) {
  gBoard.connects++;
  gBoard.clientId = clientId;
  gBoard.advance(gBoard.connectBlocksMs);
  connected_ = gBoard.wifiUp && gBoard.brokerUp;
  return connected_;
}

bool MQTTClient::publish(const char topic[], const char payload[], bool retained, int qos) {
  if (!connected_) {
    return false;
  }
  const bool reaches = gBoard.wifiUp && gBoard.brokerUp && gBoard.losePublishes == 0;
  if (gBoard.losePublishes > 0) {
    gBoard.losePublishes--;
  }
  if (reaches) {
    gBoard.messages.push_back({gBoard.clockMs, topic, payload, retained, qos});
  }
  if (!reaches || gBoard.loseConfirmations > 0) {
    gBoard.loseConfirmations -= reaches ? 1 : 0;
    gBoard.advance(static_cast<uint64_t>(gBoard.publishTimeoutMs));
    connected_ = false;
    return false;
  }
  gBoard.advance(gBoard.confirmBlocksMs);
  return true;
}
