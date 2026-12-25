#include "rig.hpp"

#include <avr/eeprom.h>
#include <string.h>

#include <random>

#include "../src/i2c_bitbang.hpp"
#include "../src/line_checksum.hpp"

HardwareSerial Serial;
HardwareSerial Serial1;
HardwareSerial Serial2;

FakeMpu mpu;
FakeEsp32 esp32;
bool buttonDown = false;
unsigned int buzzerHz = 0;
uint16_t eepromWord = 0xFFFF;

namespace {
uint32_t clockMs = 0;
uint32_t clockStartMs = 0;
uint32_t toneEndsMs = 0;
bool toneEnds = false;

void stepWorld() {
  clockMs++;
  mpu.step(seconds());
  esp32.step();
  if (toneEnds && clockMs == toneEndsMs) {
    noTone(6);
  }
}
}  // namespace

// ---- Arduino ----

uint32_t millis() { return clockMs; }

void delay(uint32_t ms) {
  while (ms-- > 0) {
    stepWorld();
  }
}

void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t, uint8_t) {}
int digitalRead(uint8_t pin) { return pin == 7 && buttonDown ? LOW : HIGH; }

void tone(uint8_t, unsigned int hz, unsigned long durationMs) {
  buzzerHz = hz;
  toneEnds = durationMs > 0;
  toneEndsMs = clockMs + durationMs;
}

void noTone(uint8_t) {
  buzzerHz = 0;
  toneEnds = false;
}

int HardwareSerial::read() {
  if (rx.empty()) {
    return -1;
  }
  const char c = rx.front();
  rx.pop_front();
  return static_cast<uint8_t>(c);
}

void HardwareSerial::drain() {
  queued_ = fmax(0, queued_ - (clockMs - drainedMs_) * bytesPerMs_);
  drainedMs_ = clockMs;
}

int HardwareSerial::availableForWrite() {
  drain();
  return SERIAL_TX_BUFFER_SIZE - 1 - static_cast<int>(ceil(queued_));
}

size_t HardwareSerial::write(const uint8_t *data, size_t length) {
  append(std::string(reinterpret_cast<const char *>(data), length));
  return length;
}

void HardwareSerial::append(const std::string &text) {
  const int room = availableForWrite();
  if (static_cast<int>(text.size()) > room) {
    blockedBytes += text.size() - room;
  }
  queued_ += text.size();
  tx += text;
}

uint16_t eeprom_read_word(const uint16_t *) { return eepromWord; }
void eeprom_update_word(uint16_t *, uint16_t value) { eepromWord = value; }

// ---- MPU6050 ----

void FakeMpu::powerCycle() {
  memset(reg, 0, sizeof(reg));
  reg[0x6B] = 0x40;
  reg[0x75] = 0x68;
}

void FakeMpu::step(double t) {
  static std::mt19937 random(1);
  static std::normal_distribution<double> noise(0, 0.005);
  const bool asleep = reg[0x6B] & 0x40;
  if (asleep || frozen) {
    return;  // the data registers keep their last content
  }

  constexpr double BANDWIDTH_HZ[] = {260, 184, 94, 44, 21, 10, 5, 260};
  const double tau = 1 / (2 * M_PI * BANDWIDTH_HZ[reg[0x1A] & 7]);
  const Vec truth = motion ? motion(t) : UPRIGHT;
  filtered_ = filtered_ + (truth + filtered_ * -1) * (0.001 / (0.001 + tau));

  const double lsbPerG = 16384 >> (reg[0x1C] >> 3 & 3);
  const double axes[] = {filtered_.x, filtered_.y, filtered_.z};
  for (int i = 0; i < 3; i++) {
    const double counts = round((axes[i] + noise(random)) * lsbPerG);
    const int16_t clipped = static_cast<int16_t>(fmax(-32768, fmin(32767, counts)));
    reg[0x3B + 2 * i] = static_cast<uint8_t>(clipped >> 8);
    reg[0x3C + 2 * i] = static_cast<uint8_t>(clipped);
  }
}

void i2cInit() {}

bool i2cProbeAddress(uint8_t address) {
  mpu.attempts++;
  return mpu.dataStuckLow || (mpu.wired && address == mpu.address);
}

bool i2cWriteRegister(uint8_t address, uint8_t reg, uint8_t value) {
  if (mpu.dataStuckLow) {
    return true;  // a line held low looks like an acknowledgement
  }
  if (!mpu.wired || address != mpu.address) {
    return false;
  }
  mpu.reg[reg] = value;
  return true;
}

bool i2cReadBytes(uint8_t address, uint8_t reg, uint8_t *buffer, uint8_t length) {
  if (mpu.dataStuckLow) {
    memset(buffer, 0, length);
    return true;
  }
  if (!mpu.wired || address != mpu.address) {
    return false;
  }
  if (mpu.everyOtherEmpty && length > 1 && ++mpu.reads % 2 == 0) {
    memset(buffer, 0, length);
    return true;
  }
  memcpy(buffer, &mpu.reg[reg], length);
  return true;
}

// ---- ESP32 ----

void FakeEsp32::step() {
  const size_t end = Serial2.tx.find('\n', readTo_);
  if (end == std::string::npos) {
    return;
  }
  const std::string line = Serial2.tx.substr(readTo_, end - readTo_);
  readTo_ = end + 1;
  if (!online) {
    return;
  }
  if (line.compare(0, 4, "HLT,") == 0) {
    health.push_back(line);
  }
  if (line.compare(0, 4, "EVT,") == 0) {
    events.push_back(line);
    const std::string ack = "ACK," + field(line, 1);
    char text[32];
    snprintf(text, sizeof(text), "%s*%04X\n", ack.c_str(),
             crc16(ack.data(), ack.data() + ack.size()));
    Serial2.rx.insert(Serial2.rx.end(), text, text + strlen(text));
  }
}

// ---- Running ----

void setClock(uint32_t ms) { clockMs = clockStartMs = ms; }
double seconds() { return (clockMs - clockStartMs) / 1000.0; }

void runUntil(double end) {
  while (seconds() < end) {
    loop();
    stepWorld();
  }
}

void pressButton() {
  buttonDown = true;
  runUntil(seconds() + 0.1);
  buttonDown = false;
  runUntil(seconds() + 0.1);
}

std::string field(const std::string &line, int index) {
  size_t start = 0;
  while (index-- > 0) {
    start = line.find(',', start);
    if (start == std::string::npos) {
      return "";
    }
    start++;
  }
  return line.substr(start, line.find_first_of(",*", start) - start);
}
