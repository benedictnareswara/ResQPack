// The part of the Arduino API the firmware uses, running on a virtual clock.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include <deque>
#include <string>

#ifndef SERIAL_TX_BUFFER_SIZE
#define SERIAL_TX_BUFFER_SIZE 64
#endif

enum { LOW, HIGH };
enum { INPUT, OUTPUT, INPUT_PULLUP };
enum { DEC = 10, HEX = 16 };
constexpr uint8_t LED_BUILTIN = 13;

uint32_t millis();
void delay(uint32_t ms);
void delayMicroseconds(unsigned int us);
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t level);
int digitalRead(uint8_t pin);
void tone(uint8_t pin, unsigned int hz, unsigned long durationMs = 0);
void noTone(uint8_t pin);

class HardwareSerial {
 public:
  void begin(uint32_t baud) { bytesPerMs_ = baud / 10000.0; }
  int available() { return static_cast<int>(rx.size()); }
  int read();
  int availableForWrite();
  size_t write(const uint8_t *data, size_t length);

  void print(const char *text) { append(text); }
  void print(char c) { append(std::string(1, c)); }
  void print(double value, int digits = 2) { printFormatted("%.*f", digits, value); }
  void print(int value, int base = DEC) { print(static_cast<long>(value), base); }
  void print(unsigned int value, int base = DEC) {
    print(static_cast<unsigned long>(value), base);
  }
  void print(long value, int base = DEC) {
    printFormatted(base == HEX ? "%lX" : "%ld", value);
  }
  void print(unsigned long value, int base = DEC) {
    printFormatted(base == HEX ? "%lX" : "%lu", value);
  }
  void println() { append("\r\n"); }
  template <typename... Args>
  void println(Args... args) {
    print(args...);
    println();
  }

  std::deque<char> rx;
  std::string tx;          // everything ever written
  size_t blockedBytes = 0; // written while the transmit buffer was full

 private:
  template <typename... Args>
  void printFormatted(const char *format, Args... args) {
    char text[64];
    snprintf(text, sizeof(text), format, args...);
    append(text);
  }
  void append(const std::string &text);
  void drain();

  double bytesPerMs_ = 1;
  double queued_ = 0;
  uint32_t drainedMs_ = 0;
};

extern HardwareSerial Serial;
extern HardwareSerial Serial1;
extern HardwareSerial Serial2;

void setup();
void loop();
