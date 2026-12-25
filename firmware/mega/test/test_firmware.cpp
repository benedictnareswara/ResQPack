// Runs the real setup() and loop() against the simulated world in rig.cpp. Each test
// gets its own process, because the firmware keeps its state in file-static variables.
#include <math.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <fstream>
#include <functional>
#include <set>

#include "../src/bridge_link.hpp"
#include "../src/bridge_protocol.hpp"
#include "../src/crash_detector.hpp"
#include "../src/gps_parser.hpp"
#include "../src/line_checksum.hpp"
#include "check.hpp"
#include "rides.hpp"
#include "rig.hpp"

namespace {

constexpr unsigned int ALARM_HZ = 1760;
constexpr unsigned int CHIRP_HZ = 880;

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

bool sensorReportedOk() { return field(esp32.health.back(), 1) == "1"; }

// Runs up to `end` with 120 ms without the sensor every 2 s.
void runWithLooseConnector(double end) {
  while (seconds() < end) {
    runUntil(seconds() + 1.88);
    mpu.wired = false;
    runUntil(seconds() + 0.12);
    mpu.wired = true;
  }
}

// Feeds the detector alone, for input that no fake sensor gives. Returns true if it
// reported a crash.
bool feed(uint32_t &now, const Vec &a, double forSeconds) {
  Impact impact;
  bool crashed = false;
  for (const uint32_t end = now + static_cast<uint32_t>(forSeconds * 1000); now < end; now += 5) {
    crashed |= updateCrashDetector(a.x, a.y, a.z, now, impact);
  }
  return crashed;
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
      for (size_t i = 1; i < esp32.health.size(); i++) {  // the first is sent before any reading
        CHECK(field(esp32.health[i], 1) == "1");
      }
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

  test("detector: only about 1 g says which way is up", [] {
    const Vec hit = {0, 0, 9};
    uint32_t now = 0;
    CHECK(!feed(now, UP, 20));
    for (const Vec &after : {Vec{0, 0, 0}, Vec{0, -0.3, 0}, Vec{0, -2, 0.5}}) {
      CHECK(!feed(now, hit, 0.01));
      CHECK(!feed(now, after, 12));
      CHECK(!feed(now, UP, 5));
    }
  });

  test("detector: a long hard turn does not teach the riding posture", [] {
    uint32_t now = 0;
    CHECK(!feed(now, UP, 20));
    CHECK(!feed(now, {0, 2.2, 0.8}, 20));
    CHECK(!feed(now, {0, 0, 5}, 0.01));
    for (int i = 0; i < 20; i++) {  // upright again, never still
      CHECK(!feed(now, leaning(i % 2 == 0 ? 8 : -8), 0.5));
    }
  });

  test("detector: an impact ends the stillness before it", [] {
    const Vec hit = {14, 0, 0};
    uint32_t now = 0;
    CHECK(!feed(now, UP, 20));
    CHECK(!feed(now, hit, 0.005));
    CHECK(!feed(now, UP, 8));
    CHECK(!feed(now, hit, 0.005));
    CHECK(!feed(now, UP, 9));
    CHECK(feed(now, UP, 2));
  });

  test("detector: the peak of an earlier pothole is not reported", [&] {
    Motion motion = {.poses = {{0, UPRIGHT, 0}, {39.7, ON_SIDE, 0.4}},
                     .hits = {{20, 30, 10, UP}, {40, 25, 4, {0, -1, 0}}},
                     .shakes = {{0, 40, 0.1}},
                     .sways = {{0, 40, 4, 5}}};
    boot(motion);
    runUntil(60);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    CHECK(stod(field(esp32.events[0], 8)) < 6);
  });

  test("detector: small bumps do not keep a severe pothole alive", [] {
    // The last bump is at 76 s. The bike is parked 62 s after the pothole.
    Motion motion = {.hits = {{20, 30, 9, UP}}, .shakes = {{0, 82, 0.1}}, .sways = {{0, 82, 4, 5}}};
    for (double t = 28; t < 82; t += 8) {
      motion.hits.push_back({t, 30, 2.5, UP});
    }
    boot(motion);
    runUntil(110);
    CHECK(esp32.events.empty());
  });

  test("detector: a peak from over a minute of bumps ago is not reported", [] {
    Motion motion = {.poses = {{0, UPRIGHT, 0}, {99.7, ON_SIDE, 0.4}},
                     .hits = {{20, 30, 9, UP}},
                     .shakes = {{0, 100, 0.1}},
                     .sways = {{0, 100, 4, 5}}};
    for (double t = 28; t <= 100; t += 8) {
      motion.hits.push_back({t, 30, 2.5, UP});
    }
    boot(motion);
    runUntil(120);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    CHECK(stod(field(esp32.events[0], 8)) < 5);
  });

  test("detector: repeated jolts do not put the alarm off", [&] {
    Motion motion = {.poses = {{0, UPRIGHT, 0}, {19.7, ON_SIDE, 0.4}}, .shakes = {{0, 20, 0.1}}};
    for (double t = 20; t < 60; t += 2) {
      motion.hits.push_back({t, 20, 3, {0, -1, 0}});
    }
    boot(motion);
    runUntil(34);
    CHECK(buzzerHz == ALARM_HZ);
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
    CHECK(sensorReportedOk());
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
    CHECK(field(esp32.health[0], 1) == "0");
    CHECK(mpu.attempts < 40);  // retries are paced

    mpu.wired = true;
    runUntil(14);
    CHECK(sensorReportedOk());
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
      CHECK(sensorReportedOk());
      fault.second();
      bool reported = false;
      while (seconds() < 16) {
        runUntil(seconds() + 0.01);
        reported |= !sensorReportedOk();
      }
      CHECK(reported);
      mpu.wired = true;
      mpu.frozen = mpu.dataStuckLow = false;
      runUntil(18);
      CHECK(sensorReportedOk());
      CHECK(esp32.events.empty());
    });
  }

  test("sensor: brownout is healed and the next crash still detected", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(12);
    mpu.powerCycle();
    runUntil(14);
    CHECK(mpu.reg[0x1C] == 0x18 && mpu.reg[0x6B] == 0x01);
    CHECK(sensorReportedOk());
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

  test("sensor: brownout just before the impact, posture afterwards is enough", [] {
    boot(rideNamed("crash onto the side, rider writhing"));
    runUntil(19.99);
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

  test("sensor: loose connector after the crash", [] {
    boot(rideNamed("crash onto the side, rider writhing"));
    runUntil(19.2);
    runWithLooseConnector(27);
    CHECK(buzzerHz == ALARM_HZ);
  });

  test("sensor: away during the crash, posture afterwards is enough", [] {
    boot(rideNamed("crash onto the side, rider writhing"));
    runUntil(19);
    mpu.wired = false;
    runUntil(40);
    CHECK(!sensorReportedOk());
    mpu.wired = true;
    runUntil(45);
    CHECK(buzzerHz == ALARM_HZ);
    runUntil(52);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    CHECK(fabs(stod(field(esp32.events[0], 8)) - 1) < 0.3);
  });

  test("sensor: away after the impact, the peak is kept", [] {
    boot(rideNamed("crash onto the side, rider writhing"));
    runUntil(20.1);
    mpu.wired = false;
    runUntil(35);
    mpu.wired = true;
    runUntil(48);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    CHECK(stod(field(esp32.events[0], 8)) > 8);
  });

  test("sensor: away while riding on, no alarm", [] {
    boot(rideNamed("pothole, smooth road"));
    runUntil(19);
    mpu.wired = false;
    runUntil(30);
    mpu.wired = true;
    runUntil(60);
    CHECK(sensorReportedOk());
    CHECK(esp32.events.empty());
  });

  for (const double stuckG : {-20.0, 3.0}) {
    test("sensor: one axis stuck at " + std::to_string(stuckG) + " g is a fault", [&] {
      boot({.shakes = {{0, 60, 0.1}}});
      runUntil(15);
      CHECK(sensorReportedOk());
      mpu.motion = [&](double t) { return Vec{0.1 * sin(9 * t), stuckG, 1}; };
      runUntil(24);
      CHECK(!sensorReportedOk());
      runUntil(35);
      CHECK(!sensorReportedOk());
      mpu.motion = [](double) { return UPRIGHT; };
      runUntil(42);
      CHECK(sensorReportedOk());
      CHECK(esp32.events.empty());
    });
  }

  test("sensor: upright axis dead is a fault", [] {
    boot();
    runUntil(5);
    mpu.motion = [](double) { return Vec{0.1, 0.1, 0}; };
    runUntil(13);
    CHECK(!sensorReportedOk());
  });

  test("sensor: every other reading empty, crash still detected", [] {
    boot(rideNamed("crash onto the side"));
    runUntil(15);
    mpu.everyOtherEmpty = true;
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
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
    CHECK(!sensorReportedOk());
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

  test("alert: a second, harder hit raises the reported peak", [] {
    Motion motion = rideNamed("crash onto the side");
    motion.hits.push_back({22.5, 25, 15, {0, -1, 0}});
    boot(motion);
    runUntil(45);
    CHECK(sentOnly("CRASH_CONFIRMED"));
    CHECK(stod(field(esp32.events[0], 8)) > 13);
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

std::string withCrc(const std::string &body) {
  char tail[8];
  snprintf(tail, sizeof(tail), "*%04X\n", crc16(body.data(), body.data() + body.size()));
  return body + tail;
}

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

  test("link: a full outbox gives up the oldest button alert, never a crash", [] {
    esp32.online = false;
    boot(rideNamed("crash onto the side"));
    runUntil(32);  // the crash is event 1
    pressButton();
    for (int i = 0; i < 9; i++) {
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
    CHECK(esp32.events.size() == 8);
    CHECK(received == std::set<std::string>({"65537", "65540", "65541", "65542", "65543", "65544",
                                             "65545", "65546"}));
  });

  test("link: a full outbox of crashes gives up the oldest", [] {
    esp32.online = false;
    boot();
    for (int i = 0; i < 9; i++) {
      queueBridgeEvent("CRASH_CONFIRMED", 5, millis());
    }
    queueBridgeEvent("MANUAL", 1, millis());
    esp32.online = true;
    runUntil(3);
    CHECK(esp32.events.size() == 8);
    CHECK(field(esp32.events[0], 1) == "65538");
    CHECK(field(esp32.events[7], 2) == "CRASH_CONFIRMED");
  });

  test("link: an ACK that is damaged or for another event is ignored", [] {
    esp32.online = false;
    boot();
    runUntil(1);
    pressButton();
    runUntil(7);
    receive(Serial2, "ACK,65537\nACK,65537*57\nACK,65537*53E4\n" + withCrc("ACK,65538") +
                         std::string(32, 'x') + withCrc("ACK,65537"));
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
      CHECK(hasValidCrc(text.c_str()));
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
    damaged.at(24) ^= 1;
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
