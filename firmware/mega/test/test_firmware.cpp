// Runs the real setup() and loop() against the simulated world in rig.cpp. Each test
// gets its own process, because the firmware keeps its state in file-static variables.
#include <math.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <fstream>
#include <functional>
#include <set>

#include "../src/bridge_protocol.hpp"
#include "../src/crash_detector.hpp"
#include "../src/gps_parser.hpp"
#include "../src/line_checksum.hpp"
#include "rides.hpp"
#include "rig.hpp"

namespace {

constexpr unsigned int ALARM_HZ = 1760;
constexpr unsigned int CHIRP_HZ = 880;

bool failed = false;

#define CHECK(condition)                                           \
  do {                                                             \
    if (!(condition)) {                                            \
      printf("    %s:%d: %s\n", __FILE__, __LINE__, #condition);   \
      failed = true;                                               \
    }                                                              \
  } while (0)

int testsRun = 0;
int testsFailed = 0;

void test(const std::string &name, const std::function<void()> &body) {
  fflush(stdout);
  const pid_t child = fork();
  if (child == 0) {
    alarm(20);  // a firmware that hangs fails its test
    body();
    // True of every scenario: nothing the firmware prints may stall the sampling.
    CHECK(Serial.blockedBytes == 0);
    CHECK(Serial2.blockedBytes == 0);
    fflush(stdout);
    _exit(failed ? 1 : 0);
  }
  int status = 0;
  waitpid(child, &status, 0);
  const bool passed = WIFEXITED(status) && WEXITSTATUS(status) == 0;
  printf("%s  %s\n", passed ? "ok  " : "FAIL", name.c_str());
  testsRun++;
  testsFailed += passed ? 0 : 1;
}

void boot(const Motion &motion = {}, uint32_t clockMs = 0) {
  mpu.motion = [motion](double t) { return motion.at(t); };
  setClock(clockMs);
  setup();
}

const Motion &rideNamed(const char *name) {
  for (const Ride &ride : RIDES) {
    if (strcmp(ride.name, name) == 0) {
      return ride.motion;
    }
  }
  printf("    no ride called %s\n", name);
  _exit(1);
}

bool sentOnly(const char *type) {
  return esp32.events.size() == 1 && field(esp32.events[0], 2) == type;
}

void receive(HardwareSerial &port, const std::string &text) {
  port.rx.insert(port.rx.end(), text.begin(), text.end());
}

// ---- Detection ----

void testRides() {
  for (const Ride &ride : RIDES) {
    test(std::string("ride: ") + ride.name, [&] {
      boot(ride.motion);
      runUntil(ride.seconds);
      CHECK(esp32.events.size() == (ride.shouldAlarm ? 1u : 0u));
      CHECK(!ride.shouldAlarm || field(esp32.events[0], 2) == "CRASH_CONFIRMED");
      CHECK(esp32.health.back() == "HLT,1,0*51");
    });
  }

  const Motion &sideCrash = rideNamed("crash onto the side");

  test("crash: mounting orientation makes no difference", [&] {
    // Rotations are applied to a detector restarted by fork, one per orientation.
    const Vec axes[] = {{1, 0, 0}, {0, 1, 0}, {1, 1, 1}, {-1, 2, 0.5}};
    for (const Vec &rawAxis : axes) {
      for (const double degrees : {90.0, 137.0, 180.0}) {
        const pid_t child = fork();
        if (child == 0) {
          const Vec k = unit(rawAxis);
          const double c = cos(degrees * RAD), s = sin(degrees * RAD);
          boot();
          mpu.motion = [&](double t) {
            const Vec v = sideCrash.at(t);
            const double along = (k.x * v.x + k.y * v.y + k.z * v.z) * (1 - c);
            const Vec cross = {k.y * v.z - k.z * v.y, k.z * v.x - k.x * v.z,
                               k.x * v.y - k.y * v.x};
            return v * c + cross * s + k * along;
          };
          runUntil(19.9);
          CHECK(buzzerHz == 0);
          runUntil(30);
          CHECK(sentOnly("CRASH_CONFIRMED"));
          fflush(stdout);
          _exit(failed ? 1 : 0);
        }
        int status = 0;
        waitpid(child, &status, 0);
        CHECK(status == 0);
      }
    }
  });

  test("crash: millis() wraps around during the assessment", [&] {
    boot(sideCrash, UINT32_MAX - 20500);
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    CHECK(abs(stoi(field(esp32.events[0], 9)) - 7300) < 400);
  });

  test("crash: reports peak and time since the impact", [&] {
    boot(sideCrash);
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    const double peakG = stod(field(esp32.events[0], 8));
    CHECK(peakG > 8 && peakG < 12);
    CHECK(abs(stoi(field(esp32.events[0], 9)) - 7300) < 400);  // 2 s hold + 5 s window
  });

  test("crash: just after power-up, motionless is enough", [] {
    boot({.hits = {{1.5, 30, 6, UP}}});
    runUntil(25);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("detector: a hold must begin within 10 s of the impact", [] {
    boot({.poses = {{0, UPRIGHT, 0}, {31, ON_SIDE, 0.2}},
          .hits = {{20, 30, 5, UP}},
          .shakes = {{0, 45, 0.1}}});
    runUntil(45);
    CHECK(esp32.events.empty());
  });

  test("detector: a hold that began in time may finish", [] {
    boot({.poses = {{0, UPRIGHT, 0}, {28.5, ON_SIDE, 0.2}},
          .hits = {{20, 30, 5, UP}},
          .shakes = {{0, 45, 0.1}}});
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("detector: weightless or all-zero input never looks like rest", [] {
    Impact impact;
    uint32_t now = 0;
    for (; now < 10000; now += 5) {
      CHECK(!updateCrashDetector(0, 0, 1, now, impact));
    }
    CHECK(!updateCrashDetector(0, 0, 9, now, impact));
    for (; now < 40000; now += 5) {
      CHECK(!updateCrashDetector(0, 0, 0, now, impact));
    }
  });
}

// ---- Sensor faults ----

void testSensor() {
  test("sensor: set to +/-16 g, 94 Hz, awake", [] {
    boot();
    runUntil(1);
    CHECK(mpu.reg[0x1C] == 0x18 && mpu.reg[0x1A] == 0x02 && mpu.reg[0x6B] == 0x01);
  });

  test("sensor: found at the alternative address", [] {
    mpu.address = 0x69;
    boot();
    runUntil(1);
    CHECK(esp32.health.back() == "HLT,1,0*51");
  });

  test("sensor: absent at boot, chirps, recovers when plugged in", [] {
    mpu.wired = false;
    boot();
    int chirps = 0;
    unsigned int before = 0;
    while (seconds() < 12) {
      runUntil(seconds() + 0.001);
      chirps += (buzzerHz == CHIRP_HZ && before != CHIRP_HZ) ? 1 : 0;
      CHECK(buzzerHz == 0 || buzzerHz == CHIRP_HZ);
      before = buzzerHz;
    }
    CHECK(chirps == 3 || chirps == 4);
    CHECK(esp32.health[0] == "HLT,0,0*50");
    CHECK(mpu.attempts < 40);  // retries are paced

    mpu.wired = true;
    runUntil(14);
    CHECK(esp32.health.back() == "HLT,1,0*51");
    runUntil(20);
    CHECK(buzzerHz == 0);
  });

  const std::pair<const char *, std::function<void()>> faults[] = {
      {"unplugged", [] { mpu.wired = false; }},
      {"readings frozen", [] { mpu.frozen = true; }},
      {"data line stuck low", [] { mpu.dataStuckLow = true; }},
  };
  for (const auto &fault : faults) {
    test(std::string("sensor: ") + fault.first + ", reported within a second", [&] {
      boot({.shakes = {{0, 60, 0.1}}});
      runUntil(15);
      CHECK(esp32.health.back() == "HLT,1,0*51");
      fault.second();
      bool reported = false;
      while (seconds() < 16) {
        runUntil(seconds() + 0.01);
        reported |= esp32.health.back() == "HLT,0,0*50";
      }
      CHECK(reported);
      mpu.wired = true;
      mpu.frozen = mpu.dataStuckLow = false;
      runUntil(18);
      CHECK(esp32.health.back() == "HLT,1,0*51");
      CHECK(esp32.events.empty());
    });
  }

  test("sensor: brownout is healed and the next crash still detected", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(12);
    mpu.powerCycle();
    runUntil(14);
    CHECK(mpu.reg[0x1C] == 0x18 && mpu.reg[0x6B] == 0x01);
    CHECK(esp32.health.back() == "HLT,1,0*51");
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("sensor: brownout caused by the impact does not lose the crash", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(20.1);
    mpu.powerCycle();
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("sensor: range lost while still awake is noticed", [] {
    boot();
    runUntil(5);
    mpu.reg[0x1C] = 0;
    runUntil(6.2);
    CHECK(mpu.reg[0x1C] == 0x18);
  });

  test("sensor: failure and recovery leave a running alert alone", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(23);
    CHECK(buzzerHz == ALARM_HZ);
    mpu.wired = false;
    while (seconds() < 26) {
      runUntil(seconds() + 0.01);
      CHECK(buzzerHz == ALARM_HZ);
    }
    mpu.wired = true;
    runUntil(45);
    CHECK(buzzerHz == ALARM_HZ);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("sensor: MISSED: destroyed by the impact, only the fault is reported", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(20.1);
    mpu.wired = false;
    runUntil(45);
    CHECK(esp32.events.empty());
    CHECK(esp32.health.back() == "HLT,0,0*50");
  });
}

// ---- Alerts and the button ----

void testAlerts() {
  test("alert: a press within 5 s cancels, nothing is sent", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(24);
    CHECK(buzzerHz == ALARM_HZ);
    pressButton();
    CHECK(buzzerHz == 0);
    runUntil(45);
    CHECK(esp32.events.empty());
  });

  test("alert: button alone sends MANUAL after 5 s, press silences", [] {
    boot();
    runUntil(5);
    pressButton();
    CHECK(buzzerHz == ALARM_HZ);
    runUntil(9.9);
    CHECK(esp32.events.empty());
    runUntil(12);
    CHECK(sentOnly("MANUAL"));
    CHECK(abs(stoi(field(esp32.events[0], 9)) - 5000) < 20);
    CHECK(fabs(stod(field(esp32.events[0], 8)) - 1) < 0.05);
    CHECK(buzzerHz == ALARM_HZ);
    pressButton();
    CHECK(buzzerHz == 0);
  });

  test("alert: tumble presses the button, crash takes over with a fresh window", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(20.2);
    pressButton();
    runUntil(26.5);  // a button window opened at 20.2 would have run out
    CHECK(esp32.events.empty());
    CHECK(buzzerHz == ALARM_HZ);
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("alert: tumble presses the button twice, crash is still raised", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(20.2);
    pressButton();
    runUntil(21);
    pressButton();
    CHECK(buzzerHz == 0);
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });

  test("alert: crash after a sent button alert is sent as well", [] {
    boot(rideNamed("severe hit, ends upright, motionless"));
    runUntil(20.2);
    pressButton();
    runUntil(45);
    CHECK(esp32.events.size() == 2);
    CHECK(field(esp32.events[0], 2) == "MANUAL");
    CHECK(field(esp32.events[1], 2) == "CRASH_CONFIRMED");
  });

  test("alert: crash right after a cancelled one is delayed, not dropped", [] {
    // The first verdict comes at about 22 s, the second at about 25 s.
    Motion motion = rideNamed("crash onto the side");
    motion.hits.push_back({22.5, 25, 6, {0, -1, 0}});
    boot(motion);
    runUntil(22.4);
    CHECK(buzzerHz == ALARM_HZ);
    runUntil(23);
    pressButton();
    CHECK(buzzerHz == 0);
    runUntil(25.8);
    CHECK(buzzerHz == 0);
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
  });
}

// ---- ESP32 link ----

void testLink() {
  test("link: event numbers continue from the EEPROM boot count", [] {
    eepromWord = 41;
    boot();
    CHECK(eepromWord == 42);
    runUntil(1);
    pressButton();
    runUntil(8);
    CHECK(sentOnly("MANUAL"));
    CHECK(field(esp32.events[0], 1) == std::to_string((42u << 16) + 1));
  });

  test("link: erased EEPROM counts as zero", [] {
    boot();
    CHECK(eepromWord == 1);
  });

  test("link: event repeats until the ESP32 comes back, then stops", [] {
    esp32.online = false;
    boot();
    runUntil(1);
    pressButton();
    runUntil(60);
    // Sent at 6 s, nine repeats at 1 s, then one every 10 s.
    size_t sent = 0;
    for (size_t at = 0; (at = Serial2.tx.find("EVT,", at)) != std::string::npos; at++) {
      sent++;
    }
    CHECK(sent == 10 + 4);
    esp32.online = true;
    runUntil(90);
    CHECK(sentOnly("MANUAL"));
    CHECK(stoi(field(esp32.events[0], 9)) > 59000);  // since_ms keeps counting
  });

  test("link: outbox keeps the newest four events", [] {
    esp32.online = false;
    boot();
    for (int i = 0; i < 6; i++) {
      pressButton();
      runUntil(seconds() + 6);
      pressButton();
    }
    esp32.online = true;
    runUntil(seconds() + 15);
    std::set<std::string> received;  // resends are on separate timers, so in any order
    for (const std::string &event : esp32.events) {
      received.insert(field(event, 1));
    }
    CHECK(esp32.events.size() == 4);
    CHECK(received == std::set<std::string>({"65539", "65540", "65541", "65542"}));
  });

  test("link: an ACK that is damaged or for another event is ignored", [] {
    esp32.online = false;
    boot();
    runUntil(1);
    pressButton();
    runUntil(7);
    receive(Serial2, "ACK,65537*56\nACK,65538*58\nxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxACK,65537*57\n");
    esp32.online = true;
    runUntil(9);
    CHECK(sentOnly("MANUAL"));
  });

  test("link: HLT every 10 s", [] {
    boot();
    runUntil(41);
    CHECK(esp32.health.size() == 1 + 1 + 4);  // unknown at boot, then healthy, then timed
  });

  test("link: protocol vectors", [] {
    std::ifstream file(VECTORS_PATH);
    std::string verdict, text;
    int events = 0, health = 0, acks = 0;
    while (file >> verdict && std::getline(file >> std::ws, text)) {
      const std::string kind = text.substr(0, 4);
      uint32_t seq = 0;
      CHECK(parseAckLine(text.c_str(), seq) == (verdict == "ok" && kind == "ACK,"));
      if (verdict != "ok") {
        continue;
      }
      CHECK(hasValidChecksum(text.c_str()));
      char line[BRIDGE_LINE_SIZE];
      if (kind == "ACK,") {
        acks++;
        CHECK(std::to_string(seq) == field(text, 1));
      } else if (kind == "HLT,") {
        health++;
        formatHealthLine(line, field(text, 1) == "1", field(text, 2) == "1");
        CHECK(line == text + "\n");
      } else {
        events++;
        const std::string type = field(text, 2);
        const BridgeEvent event = {
            static_cast<uint32_t>(stoul(field(text, 1))), type.c_str(), field(text, 3) == "1",
            static_cast<int32_t>(lround(stod(field(text, 4)) * 1e6)),
            static_cast<int32_t>(lround(stod(field(text, 5)) * 1e6)),
            static_cast<uint32_t>(stoul(field(text, 6))), stof(field(text, 8))};
        formatEventLine(line, event, stoul(field(text, 9)));
        CHECK(line == text + "\n");
      }
    }
    CHECK(events > 0 && health > 0 && acks > 0);
  });

  test("link: extreme values fit the line, small negatives keep their sign", [] {
    char line[BRIDGE_LINE_SIZE];
    BridgeEvent event = {UINT32_MAX, "CRASH_CONFIRMED", true, -89999999, -179999999,
                         UINT32_MAX, 27.713f};
    CHECK(formatEventLine(line, event, UINT32_MAX) == strlen(line));
    CHECK(line[strlen(line) - 1] == '\n');
    event.latitudeE6 = -42;
    formatEventLine(line, event, 0);
    CHECK(field(line, 4) == "-0.000042");
  });
}

// ---- GPS ----

std::string rmc(const std::string &body) {
  char tail[8];
  snprintf(tail, sizeof(tail), "*%02X\r\n", xorChecksum(body.data(), body.data() + body.size()));
  return "$" + body + tail;
}

bool gives(const std::string &sentence, int32_t latE6, int32_t lonE6) {
  receive(Serial1, sentence);
  runUntil(seconds() + 0.002);
  return hasFreshFix() && getLatestFix().latitudeE6 == latE6 &&
         getLatestFix().longitudeE6 == lonE6;
}

void testGps() {
  test("gps: coordinates are exact to a millionth of a degree", [] {
    boot();
    CHECK(gives(rmc("GPRMC,010203.00,A,0614.92308,S,10650.45742,E,0.1,,241226,,,A"),
                -6248718, 106840957));
  });

  test("gps: the equator and prime meridian are places", [] {
    boot();
    CHECK(gives(rmc("GNRMC,010203.00,A,0000.00000,N,10919.99980,E,0.1,,241226,,,A"),
                0, 109333330));
    CHECK(gives(rmc("GNRMC,010203.00,A,0000.60000,S,00000.00000,W,0.1,,241226,,,A"),
                -10000, 0));
  });

  test("gps: damaged or malformed sentences change nothing", [] {
    boot();
    const std::string good = rmc("GPRMC,010203.00,A,0614.92308,S,10650.45742,E,0.1,,241226,,,A");
    CHECK(gives(good, -6248718, 106840957));
    std::string damaged = good;
    damaged[24] ^= 1;
    for (const std::string &bad : {
             damaged,
             std::string("$GPRMC,010203.00,A,0714.92308,S,10650.45742,E,0.1,,241226,,,A\r\n"),
             rmc("GPRMC,010203.00,V,0714.92308,S,10650.45742,E,0.1,,241226,,,A"),
             rmc("GPRMC,010203.00,A,714.92308,S,10650.45742,E,0.1,,241226,,,A"),
             rmc("GPRMC,010203.00,A,0761.00000,S,10650.45742,E,0.1,,241226,,,A"),
             rmc("GPRMC,010203.00,A,,,,,0.1,,241226,,,A"),
             rmc("GPRMC,010203.00,A,0714.92308,X,10650.45742,E,0.1,,241226,,,A"),
             std::string(300, 'x') + "\n"}) {
      CHECK(gives(bad, -6248718, 106840957));
    }
  });

  test("gps: an old fix is sent as last known position, not as valid", [] {
    boot();
    CHECK(gives(rmc("GPRMC,010203.00,A,0614.92308,S,10650.45742,E,0.1,,241226,,,A"),
                -6248718, 106840957));
    runUntil(12);
    pressButton();
    runUntil(20);
    CHECK(sentOnly("MANUAL"));
    CHECK(field(esp32.events[0], 3) == "0");
    CHECK(field(esp32.events[0], 4) == "-6.248718");
  });
}

void testConsole() {
  test(ENABLE_SERIAL_TEST_COMMANDS ? "console: bench build injects a crash"
                                   : "console: the vest build ignores it", [] {
    boot();
    runUntil(1);
    receive(Serial, "c");
    runUntil(8);
    CHECK(esp32.events.size() == ENABLE_SERIAL_TEST_COMMANDS);
  });
}

}  // namespace

int main() {
  if (!ENABLE_SERIAL_TEST_COMMANDS) {
    testRides();
    testSensor();
    testAlerts();
    testLink();
    testGps();
  }
  testConsole();
  printf("%d tests, %d failed\n", testsRun, testsFailed);
  return testsFailed == 0 ? 0 : 1;
}
