// The part of 256dpi/MQTT that main.cpp uses, with the signatures of version 2.5.2.
#pragma once

#include "WiFi.h"

class MQTTClient {
 public:
  explicit MQTTClient(int) {}
  void begin(const char[], int, WiFiClient &) {}
  void setOptions(int keepAlive, bool cleanSession, int timeout);
  void setWill(const char topic[], const char payload[], bool retained, int qos);
  bool connect(const char clientId[], const char username[], const char password[]);
  bool publish(const char topic[], const char payload[], bool retained, int qos);
  bool loop() { return connected_; }
  bool connected();

 private:
  bool connected_ = false;
};
