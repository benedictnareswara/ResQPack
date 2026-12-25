#pragma once

enum { WL_CONNECTED = 3, WL_DISCONNECTED = 6 };
enum { WIFI_STA = 1 };

class FakeWiFi {
 public:
  void mode(int) {}
  void begin(const char *ssid, const char *password);
  void disconnect() {}
  int status();

 private:
  bool begun_ = false;
};
extern FakeWiFi WiFi;

class WiFiClient {};
