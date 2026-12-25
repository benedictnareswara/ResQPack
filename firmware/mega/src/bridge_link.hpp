// Delivers events to the ESP32 and keeps repeating each one until it is
// acknowledged. Owns Serial2.
#pragma once

#include <Arduino.h>

// Counts this boot in EEPROM, which makes event numbers unique across power cycles.
void initBridgeLink();

// Takes the current GPS fix. `triggerMs` is the millis() of the impact or press.
void queueBridgeEvent(const char *type, float accelG, uint32_t triggerMs);

// Call every loop. Reads acknowledgements, sends what is due, never waits.
void updateBridgeLink(bool sensorOk);
