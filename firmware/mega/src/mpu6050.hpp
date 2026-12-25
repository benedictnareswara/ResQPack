// MPU6050 accelerometer over the bit-banged bus, including noticing that it has
// stopped working and bringing it back.
#pragma once

#include <Arduino.h>

#include "types.hpp"

// Call once per sample interval. Returns true with a reading that can be trusted.
// Otherwise it may spend a few milliseconds setting the sensor up again.
bool sampleMpu6050(AccelG &accel, uint32_t nowMs);

// False until the first good reading, and again whenever readings stop or
// cannot be true.
bool isMpuHealthy();
