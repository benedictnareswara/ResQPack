// The world around the ESP32: a clock that only moves when told to, the Mega's end of
// the UART, a WiFi network and an MQTT broker. The tests set it up and read it back;
// the fake Arduino classes act on it.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

struct FakeBoard {
  uint64_t clockMs = 0;     // millis() is the low 32 bits.
  uint64_t bootEpochMs = 0;  // Wall-clock time at clockMs 0. 0 means that NTP has not answered.
  bool ntpRequested = false;

  bool wifiUp = true;
  std::vector<uint64_t> wifiBeginsMs;

  bool brokerUp = true;
  uint32_t connectBlocksMs = 0;
  uint32_t confirmBlocksMs = 0;
  int losePublishes = 0;     // The next n publishes never reach the broker.
  int loseConfirmations = 0;  // The next n reach it, but its answer gets lost.
  int publishTimeoutMs = 0;
  int keepAliveS = 0;
  std::string clientId;
  std::string willTopic;
  std::string willPayload;
  bool willRetained = false;
  int connects = 0;

  struct Message {
    uint64_t atMs;
    std::string topic;
    std::string payload;
    bool retained;
    int qos;
  };
  std::vector<Message> messages;  // Everything the broker received.

  struct Line {
    uint64_t atMs;
    std::string text;
  };
  std::deque<Line> megaSends;  // In order of time. Moves to the UART when its time comes.
  std::deque<char> uart;
  size_t uartCapacity = 256;  // The Arduino core's default.
  size_t uartLostBytes = 0;
  std::string toMega;

  // Moves time on, also while the firmware is blocked in a network call.
  void advance(uint64_t ms);
};

extern FakeBoard gBoard;
