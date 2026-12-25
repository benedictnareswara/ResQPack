// What test_link.cpp can do with a board. Each shared object exports one of these.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct MegaBoard {
  void (*boot)();
  // Runs one millisecond. `received` and the result are the bytes on the UART.
  std::string (*step)(const std::string &received, bool buttonDown, bool crash);
};

struct Esp32Board {
  void (*boot)(uint64_t epochMs);
  void (*receive)(char c);
  // Runs until the clock reaches `ms` since boot. `published` collects the events that
  // reached the broker.
  std::string (*step)(uint64_t ms, bool brokerUp, bool loseConfirmation,
                      std::vector<std::string> &published);
};
