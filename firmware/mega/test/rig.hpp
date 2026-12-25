// The world around the firmware: a virtual clock, an MPU6050 modelled at register
// level behind i2c_bitbang.hpp, and an ESP32 that acknowledges events.
#pragma once

#include <Arduino.h>

#include <functional>
#include <string>
#include <vector>

#include "motion.hpp"

struct FakeMpu {
  std::function<Vec(double seconds)> motion;
  uint8_t address = 0x68;
  bool wired = true;      // false: nothing on the bus
  bool dataStuckLow = false;
  bool frozen = false;    // answers, but the readings never change
  bool everyOtherEmpty = false;  // a loose data line: every second reading is all zeros
  int reads = 0;
  int attempts = 0;       // address probes, i.e. how often a set-up was tried

  uint8_t reg[128];
  FakeMpu() { powerCycle(); }
  void powerCycle();      // back to the power-on defaults: asleep, +/-2 g
  void step(double seconds);

 private:
  Vec filtered_ = {0, 0, 0};
};

struct FakeEsp32 {
  bool online = true;
  std::vector<std::string> events;  // EVT lines, without the newline
  std::vector<std::string> health;  // HLT lines
  void step();

 private:
  size_t readTo_ = 0;
};

extern FakeMpu mpu;
extern FakeEsp32 esp32;
extern bool buttonDown;
extern unsigned int buzzerHz;     // 0 = silent
extern uint16_t eepromWord;

void setClock(uint32_t ms);
double seconds();                 // since setClock()
void runUntil(double seconds);    // calls loop() once per millisecond
void pressButton();               // 100 ms press

// The `index`-th comma separated field of a line.
std::string field(const std::string &line, int index);
