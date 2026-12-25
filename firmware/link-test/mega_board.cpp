#include "board.hpp"
#include "rig.hpp"

namespace {

const char GPS_SENTENCE[] =
    "$GPRMC,010203.00,A,0614.92308,S,10650.45742,E,0.1,,241226,,,A*6C\r\n";

void boot() {
  esp32.online = false;  // the rig's own ESP32 stays out of it
  setup();
}

std::string step(const std::string &received, bool down, bool crash) {
  static size_t readTo = 0;
  Serial2.rx.insert(Serial2.rx.end(), received.begin(), received.end());
  if (millis() % 1000 == 0) {
    Serial1.rx.insert(Serial1.rx.end(), GPS_SENTENCE, GPS_SENTENCE + sizeof(GPS_SENTENCE) - 1);
  }
  if (crash) {
    Serial.rx.push_back('c');
  }
  buttonDown = down;
  loop();
  delay(1);
  const std::string sent = Serial2.tx.substr(readTo);
  readTo = Serial2.tx.size();
  return sent;
}

}  // namespace

extern "C" const MegaBoard board = {boot, step};
