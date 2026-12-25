#include <Arduino.h>
#include <MQTT.h>
#include <WiFi.h>
#include <sys/time.h>

#include <utility>

#include "board.hpp"
#include "fake_board.hpp"

void setup();
void loop();

namespace {

void boot(uint64_t epochMs) {
  gBoard.bootEpochMs = epochMs;
  setup();
}

void receive(char c) {
  if (gBoard.uart.size() < gBoard.uartCapacity) {
    gBoard.uart.push_back(c);
  }
}

std::string step(uint64_t ms, bool brokerUp, bool loseConfirmation,
                 std::vector<std::string> &published) {
  if (gBoard.clockMs >= ms) {
    return "";  // still blocked in a network call
  }
  gBoard.brokerUp = brokerUp;
  gBoard.loseConfirmations = loseConfirmation ? 1 : 0;
  gBoard.advance(ms - gBoard.clockMs);
  loop();
  for (const FakeBoard::Message &message : gBoard.messages) {
    if (message.topic.ends_with("/events")) {
      published.push_back(message.payload);
    }
  }
  gBoard.messages.clear();
  return std::exchange(gBoard.toMega, "");
}

}  // namespace

extern "C" const Esp32Board board = {boot, receive, step};
