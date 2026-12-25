// Every pin and timing value in one place. The crash detection thresholds are in
// detection_config.hpp.
#pragma once

#include <Arduino.h>

inline constexpr uint8_t LED_PIN = LED_BUILTIN;
inline constexpr uint8_t BUZZER_PIN = 6;
inline constexpr uint8_t BUTTON_PIN = 7;

// Continuous tone = alarm. A short low chirp = the crash sensor is not working.
inline constexpr uint16_t ALARM_TONE_HZ = 1760;
inline constexpr uint16_t FAULT_CHIRP_HZ = 880;
inline constexpr uint16_t FAULT_CHIRP_MS = 60;
inline constexpr uint32_t FAULT_CHIRP_INTERVAL_MS = 3000;

inline constexpr uint32_t GPS_BAUD = 9600;
inline constexpr uint32_t BRIDGE_BAUD = 115200;
inline constexpr uint32_t GPS_FIX_STALE_MS = 10000;
inline constexpr uint32_t CRASH_CANCEL_WINDOW_MS = 5000;
inline constexpr uint32_t EVENT_COOLDOWN_MS = 3000;
inline constexpr uint32_t BUTTON_DEBOUNCE_MS = 40;
inline constexpr uint32_t LOG_INTERVAL_MS = 500;

// Impacts last tens of milliseconds, so 200 Hz puts several samples on each one.
inline constexpr uint32_t MPU_SAMPLE_INTERVAL_MS = 5;
inline constexpr uint32_t MPU_CONFIG_CHECK_INTERVAL_MS = 1000;
inline constexpr uint32_t MPU_RETRY_INTERVAL_MS = 1000;
// No new reading for this long means the sensor is dead, asleep or unplugged.
inline constexpr uint32_t MPU_DEAD_MS = 200;
// Over seconds a body averages 1 g. An average outside this range means a broken axis.
inline constexpr float MPU_AVERAGE_MIN_G = 0.5f;
inline constexpr float MPU_AVERAGE_MAX_G = 2.0f;
inline constexpr uint32_t MPU_IMPLAUSIBLE_MS = 5000;

// ESP32 link. An event is repeated until the ESP32 acknowledges it.
inline constexpr uint8_t OUTBOX_SLOTS = 8;
inline constexpr uint8_t FAST_SEND_ATTEMPTS = 10;
inline constexpr uint32_t FAST_RESEND_INTERVAL_MS = 1000;
inline constexpr uint32_t SLOW_RESEND_INTERVAL_MS = 10000;
inline constexpr uint32_t HEALTH_INTERVAL_MS = 10000;
inline constexpr uint16_t BOOT_COUNT_EEPROM_ADDRESS = 0;

// I2C bit-bang configuration (Mega 2560: SDA=pin 20/PD1, SCL=pin 21/PD0).
// i2c_bitbang.cpp drives PD1/PD0 through the port registers directly.
inline constexpr uint8_t I2C_HALF_CYCLE_US = 5;  // ~100 kHz clock

// MPU6050 I2C addresses (AD0 pin selects between the two)
inline constexpr uint8_t MPU6050_DEFAULT_ADDRESS = 0x68;
inline constexpr uint8_t MPU6050_ALT_ADDRESS = 0x69;

// Bench-test console on Serial. Lets every alert path be exercised from the serial
// monitor without producing a real impact, see docs/PROTOCOL.md.
//
// A test-injected crash is indistinguishable from a real one downstream: it drives the
// same state machine and publishes the same event to the live MQTT broker. It is
// therefore off unless the bench build in platformio.ini turns it on.
#ifndef ENABLE_SERIAL_TEST_COMMANDS
#define ENABLE_SERIAL_TEST_COMMANDS 0
#endif

// Impact magnitude reported for a console-injected crash.
inline constexpr float TEST_INJECTED_CRASH_G = 9.9f;
