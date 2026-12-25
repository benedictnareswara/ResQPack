// Runs the real i2c_bitbang.cpp against an I2C register device modelled at pin level. The
// driver waits after every step, so the device looks at the two lines in each delay.
#include <Arduino.h>
#include <avr/io.h>
#include <string.h>

#include "../src/i2c_bitbang.hpp"
#include "check.hpp"

volatile uint8_t DDRD, PORTD, PIND;

namespace {

constexpr uint8_t SCL = 1 << 0;
constexpr uint8_t SDA = 1 << 1;

struct Device {
  enum State { IDLE, LISTENING, ACKING, SENDING, WAITING_FOR_ACK } state = IDLE;
  uint8_t reg[128] = {};
  uint8_t pointer = 0;
  uint8_t shift = 0;
  int bits = 0;
  int bytes = 0;  // since the START
  bool reading = false;
  bool holdsSda = false;
  bool scl = true, sda = true;

  void step() {
    CHECK(((DDRD & PORTD) & (SCL | SDA)) == 0);  // open drain: a line is never driven high
    const bool newScl = !(DDRD & SCL);
    const bool newSda = !(DDRD & SDA) && !holdsSda;
    if (scl && newScl && sda != newSda) {
      state = newSda ? IDLE : LISTENING;  // STOP or START
      bits = bytes = 0;
    } else if (!scl && newScl) {
      rise(newSda);
    } else if (scl && !newScl) {
      fall();
    }
    scl = newScl;
    sda = !(DDRD & SDA) && !holdsSda;
    PIND = (scl ? SCL : 0) | (sda ? SDA : 0);
  }

  void rise(bool level) {
    if (state == LISTENING) {
      shift = shift << 1 | level;
      bits++;
    } else if (state == WAITING_FOR_ACK && level) {
      state = IDLE;  // the master has read enough
    }
  }

  void fall() {
    if (state == LISTENING && bits == 8) {
      holdsSda = accept();
      state = holdsSda ? ACKING : IDLE;
    } else if (state == ACKING || state == WAITING_FOR_ACK) {
      holdsSda = false;
      bits = 0;
      state = reading ? SENDING : LISTENING;
      if (reading) {
        shift = reg[pointer++];
        sendBit();
      }
    } else if (state == SENDING) {
      if (++bits == 8) {
        holdsSda = false;
        state = WAITING_FOR_ACK;
      } else {
        sendBit();
      }
    }
  }

  void sendBit() { holdsSda = !(shift >> (7 - bits) & 1); }

  bool accept() {
    if (bytes++ == 0) {
      reading = shift & 1;
      return shift >> 1 == 0x68;
    }
    if (bytes == 2) {
      pointer = shift;
    } else {
      reg[pointer++] = shift;
    }
    return true;
  }
};

Device device;

}  // namespace

void delayMicroseconds(unsigned int) { device.step(); }

int main() {
  i2cInit();
  CHECK(i2cProbeAddress(0x68));
  CHECK(!i2cProbeAddress(0x69));

  CHECK(i2cWriteRegister(0x68, 0x1C, 0x18));
  CHECK(device.reg[0x1C] == 0x18);
  CHECK(!i2cWriteRegister(0x69, 0x1C, 0xFF));
  CHECK(device.reg[0x1C] == 0x18);

  const uint8_t expected[6] = {0xFF, 0x00, 0xA5, 0x5A, 0x01, 0x80};
  memcpy(&device.reg[0x3B], expected, sizeof(expected));
  uint8_t read[6] = {};
  CHECK(i2cReadBytes(0x68, 0x3B, read, sizeof(read)));
  CHECK(memcmp(read, expected, sizeof(read)) == 0);
  CHECK(device.state == Device::IDLE && !device.holdsSda);  // it was told to stop sending
  CHECK(!i2cReadBytes(0x69, 0x3B, read, sizeof(read)));

  // The Mega resets in the middle of a read while the device pulls the line low.
  device.reg[0x3B] = 0;
  device.pointer = 0x3B;
  device.state = Device::ACKING;
  device.reading = device.holdsSda = true;
  i2cInit();
  CHECK(!device.holdsSda);
  CHECK(i2cReadBytes(0x68, 0x3B, read, sizeof(read)));
  CHECK(read[0] == 0 && read[2] == 0xA5);

  printf("%s  i2c: probe, write, read and bus recovery\n", failed ? "FAIL" : "ok  ");
  return failed ? 1 : 0;
}
