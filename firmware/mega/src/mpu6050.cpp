// A sensor that browns out wakes up asleep at +/-2 g and still acknowledges every
// read, so success on the bus proves nothing. A reading only counts if it differs
// from the one before (noise alone moves a live sensor by several counts) and the
// configuration is read back every second.
#include "mpu6050.hpp"

#include <math.h>
#include <string.h>

#include "app_config.hpp"
#include "i2c_bitbang.hpp"

namespace {

constexpr uint8_t REG_CONFIG = 0x1A;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1 = 0x6B;

struct RegisterValue {
  uint8_t reg;
  uint8_t value;
};

// None of these is 0x00 or the power-on default, so neither a reset sensor nor a
// data line stuck low can pass for a configured one.
constexpr RegisterValue SETTINGS[] = {
    {REG_PWR_MGMT_1, 0x01},    // awake, clocked from the gyro oscillator
    {REG_CONFIG, 0x02},        // 94 Hz low-pass, just under half the sample rate
    {REG_ACCEL_CONFIG, 0x18},  // +/-16 g
};
constexpr float G_PER_LSB = 1.0f / 2048.0f;
constexpr float AVERAGE_WEIGHT = MPU_SAMPLE_INTERVAL_MS / 1000.0f;  // time constant 1 s

uint8_t gAddress = MPU6050_DEFAULT_ADDRESS;
bool gConfigured = false;
bool gHealthy = false;
bool gRetryWaiting = false;
uint32_t gLastAttemptMs = 0;
uint32_t gLastConfigCheckMs = 0;
uint32_t gLastGoodMs = 0;
uint8_t gLastRaw[6] = {};
float gAverageG = 1.0f;
uint32_t gLastPlausibleMs = 0;

bool settingsMatch() {
  for (const RegisterValue &setting : SETTINGS) {
    uint8_t value = 0;
    if (!i2cReadBytes(gAddress, setting.reg, &value, 1) || value != setting.value) {
      return false;
    }
  }
  return true;
}

bool configure() {
  i2cInit();  // also frees a sensor that was cut off in the middle of a byte
  if (i2cProbeAddress(MPU6050_DEFAULT_ADDRESS)) {
    gAddress = MPU6050_DEFAULT_ADDRESS;
  } else if (i2cProbeAddress(MPU6050_ALT_ADDRESS)) {
    gAddress = MPU6050_ALT_ADDRESS;
  } else {
    return false;
  }

  for (const RegisterValue &setting : SETTINGS) {
    if (!i2cWriteRegister(gAddress, setting.reg, setting.value)) {
      return false;
    }
  }
  return settingsMatch();
}

void markFailed(const char *reason) {
  gConfigured = false;
  gHealthy = false;
  gRetryWaiting = false;
  Serial.print("MPU: ");
  Serial.println(reason);
}

bool readFresh(AccelG &accel) {
  uint8_t raw[sizeof(gLastRaw)];
  if (!i2cReadBytes(gAddress, REG_ACCEL_XOUT_H, raw, sizeof(raw)) ||
      memcmp(raw, gLastRaw, sizeof(raw)) == 0) {
    return false;
  }
  memcpy(gLastRaw, raw, sizeof(raw));

  const int16_t x = static_cast<int16_t>(raw[0] << 8 | raw[1]);
  const int16_t y = static_cast<int16_t>(raw[2] << 8 | raw[3]);
  const int16_t z = static_cast<int16_t>(raw[4] << 8 | raw[5]);
  if (x == 0 && y == 0 && z == 0) {
    return false;
  }
  accel = {x * G_PER_LSB, y * G_PER_LSB, z * G_PER_LSB};
  return true;
}

// An axis can fail on its own while the others keep every reading different.
bool isPlausible(const AccelG &accel, uint32_t nowMs) {
  const float magnitudeG = sqrtf(accel.x * accel.x + accel.y * accel.y + accel.z * accel.z);
  gAverageG += AVERAGE_WEIGHT * (magnitudeG - gAverageG);
  if (gAverageG >= MPU_AVERAGE_MIN_G && gAverageG <= MPU_AVERAGE_MAX_G) {
    gLastPlausibleMs = nowMs;
  }
  return nowMs - gLastPlausibleMs < MPU_IMPLAUSIBLE_MS;
}

}  // namespace

bool sampleMpu6050(AccelG &accel, uint32_t nowMs) {
  if (!gConfigured) {
    if (gRetryWaiting && nowMs - gLastAttemptMs < MPU_RETRY_INTERVAL_MS) {
      return false;
    }
    gLastAttemptMs = nowMs;
    gConfigured = configure();
    gRetryWaiting = !gConfigured;
    gLastConfigCheckMs = nowMs;
    gLastGoodMs = nowMs;
    Serial.println(gConfigured ? "MPU: configured" : "MPU: no answer, check SDA=20 SCL=21");
    return false;
  }

  if (nowMs - gLastConfigCheckMs >= MPU_CONFIG_CHECK_INTERVAL_MS) {
    gLastConfigCheckMs = nowMs;
    if (!settingsMatch()) {
      markFailed("settings lost");
      return false;
    }
  }

  if (readFresh(accel)) {
    gLastGoodMs = nowMs;
    const bool plausible = isPlausible(accel, nowMs);
    if (gHealthy && !plausible) {
      Serial.println("MPU: implausible readings");
    }
    gHealthy = plausible;
    return plausible;
  }
  if (nowMs - gLastGoodMs >= MPU_DEAD_MS) {
    markFailed("no live readings");
  }
  return false;
}

bool isMpuHealthy() {
  return gHealthy;
}
