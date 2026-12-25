// The part of the Arduino core that main.cpp uses.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#define SERIAL_8N1 0x800001c

uint32_t millis();
void configTime(long gmtOffsetS, int daylightOffsetS, const char *server1, const char *server2 = nullptr,
                const char *server3 = nullptr);

// The debug console. Nothing reads it.
struct FakeSerial {
  void begin(unsigned long) {}
  template <typename T>
  void print(const T &, int = 0) {}
  template <typename T>
  void println(const T &, int = 0) {}
};
extern FakeSerial Serial;

class FakeSerial2 {
 public:
  size_t setRxBufferSize(size_t size);
  void begin(unsigned long, uint32_t, int, int) { begun_ = true; }
  int available();
  int read();
  void print(const char *text);

 private:
  bool begun_ = false;
};
extern FakeSerial2 Serial2;

struct FakeEsp {
  // MAC a0:b1:c2:11:22:33, lowest byte first as on the chip.
  uint64_t getEfuseMac() { return 0x332211c2b1a0ULL; }
};
extern FakeEsp ESP;
