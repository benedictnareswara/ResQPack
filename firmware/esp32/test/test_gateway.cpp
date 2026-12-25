// Runs the real main.cpp against a fake board, broker and Mega.
#include <Arduino.h>
#include <MQTT.h>
#include <WiFi.h>
#include <sys/time.h>

#include "bridge_line.hpp"
#include "bridge_text.hpp"
#include "check.hpp"
#include "event_queue.hpp"
#include "fake_board.hpp"
#include "payload.hpp"

// Two copies of the firmware, each with its own globals: the second one is the same
// board after a reset. The headers above are guarded, so only main.cpp's own code
// ends up inside the namespaces.
namespace board {
#include "../src/main.cpp"
}
namespace rebooted {
#include "../src/main.cpp"
}

namespace {

const uint64_t EPOCH_MS = 1800000000000ULL;
const char *const EVENTS = "resqpack/v1/devices/resqpack-esp32-01/events";
const char *const STATUS = "resqpack/v1/devices/resqpack-esp32-01/status";

void run(uint64_t ms, void (*loop)() = board::loop) {
  const uint64_t endMs = gBoard.clockMs + ms;
  while (gBoard.clockMs < endMs) {
    gBoard.advance(10);
    loop();
  }
}

void send(const std::string &line, uint64_t inMs = 0) {
  gBoard.megaSends.push_back({gBoard.clockMs + inMs, line + "\n"});
}

// An event as the Mega's outbox sends it: at once, then every second.
void sendRepeatedly(uint32_t seq, uint32_t sinceMs, uint32_t copies) {
  for (uint32_t i = 0; i < copies; i++) {
    send(eventLine(seq, sinceMs + i * 1000), i * 1000);
  }
}

std::vector<FakeBoard::Message> received(const std::string &topic) {
  std::vector<FakeBoard::Message> matching;
  for (const FakeBoard::Message &message : gBoard.messages) {
    if (message.topic == topic) {
      matching.push_back(message);
    }
  }
  return matching;
}

std::string field(const FakeBoard::Message &message, const char *name) {
  return parseFlatJson(message.payload)[name];
}

std::string ackFor(uint32_t seq) { return withChecksum("ACK," + std::to_string(seq)) + "\n"; }

void bootOnline() {
  gBoard.bootEpochMs = EPOCH_MS;
  board::setup();
  run(5000);
  CHECK_EQ(received(STATUS).size(), 1u);
}

void eventIsPublishedAndAcked() {
  bootOnline();
  const uint64_t triggerMs = gBoard.clockMs + 10 - 5000;
  send(eventLine(65537, 5000));
  run(10);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 1u);
  CHECK(events.at(0).retained);
  CHECK_EQ(events.at(0).qos, 1);
  CHECK_EQ(field(events.at(0), "seq"), "65537");
  CHECK_EQ(field(events.at(0), "lat"), "-6.248718");
  CHECK_EQ(field(events.at(0), "ts_ms"), std::to_string(EPOCH_MS + triggerMs));
  CHECK_EQ(gBoard.toMega, ackFor(65537));
}

void noAckBeforeBrokerConfirms() {
  bootOnline();
  gBoard.losePublishes = 1;
  send(eventLine(1, 5000));
  run(5000);
  CHECK_EQ(received(EVENTS).size(), 0u);
  CHECK_EQ(gBoard.toMega, "");
  run(5000);
  CHECK_EQ(received(EVENTS).size(), 1u);
  CHECK_EQ(gBoard.toMega, ackFor(1));
}

void lostConfirmationRepeatsTheSameEvent() {
  bootOnline();
  gBoard.loseConfirmations = 1;
  send(eventLine(1, 5000));
  run(10);
  CHECK_EQ(received(EVENTS).size(), 1u);
  CHECK_EQ(gBoard.toMega, "");
  run(10000);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 2u);
  // The dashboard drops the copy by its seq, and both must name the same moment.
  CHECK_EQ(field(events.at(0), "seq"), field(events.at(1), "seq"));
  CHECK_EQ(field(events.at(0), "ts_ms"), field(events.at(1), "ts_ms"));
  CHECK_EQ(gBoard.toMega, ackFor(1));
}

void resendsAreNotPublishedTwice() {
  bootOnline();
  gBoard.brokerUp = false;
  gBoard.losePublishes = 1;
  sendRepeatedly(1, 5000, 10);
  run(12000);
  CHECK_EQ(gBoard.toMega, "");
  gBoard.brokerUp = true;
  run(5000);
  CHECK_EQ(received(EVENTS).size(), 1u);
  CHECK_EQ(gBoard.toMega, ackFor(1));

  // The ACK got lost on the UART, so the Mega sends the event once more.
  gBoard.toMega.clear();
  send(eventLine(1, 25000));
  run(10);
  CHECK_EQ(gBoard.toMega, ackFor(1));
  CHECK_EQ(received(EVENTS).size(), 1u);
}

void publishedEventIsReackedWhileOffline() {
  bootOnline();
  send(eventLine(1, 5000));
  run(10);
  gBoard.toMega.clear();
  gBoard.wifiUp = false;
  send(eventLine(1, 6000));
  run(10);
  CHECK_EQ(gBoard.toMega, ackFor(1));
}

void tenMinutesWithoutWiFi() {
  bootOnline();
  gBoard.wifiUp = false;
  const uint64_t triggerMs = gBoard.clockMs + 10 - 5000;
  send(eventLine(1, 5000));
  send(eventLine(2, 5000, "MANUAL"), 60000);
  run(600000);
  CHECK_EQ(received(EVENTS).size(), 0u);
  CHECK_EQ(gBoard.toMega, "");

  gBoard.wifiUp = true;
  run(10000);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 2u);
  CHECK_EQ(field(events.at(0), "seq"), "1");
  CHECK_EQ(field(events.at(1), "seq"), "2");
  CHECK_EQ(field(events.at(0), "ts_ms"), std::to_string(EPOCH_MS + triggerMs));
  CHECK_EQ(gBoard.toMega, ackFor(1) + ackFor(2));
}

void resetWithEventsQueued() {
  gBoard.bootEpochMs = EPOCH_MS;
  gBoard.brokerUp = false;
  board::setup();
  const uint64_t triggerMs = gBoard.clockMs + 10 - 5000;
  for (uint32_t seq = 1; seq <= 4; seq++) {
    send(eventLine(seq, 5000));
  }
  run(10000);
  CHECK_EQ(gBoard.toMega, "");

  Serial2 = FakeSerial2();
  gBoard.brokerUp = true;
  rebooted::setup();
  for (uint32_t seq = 1; seq <= 4; seq++) {
    send(eventLine(seq, static_cast<uint32_t>(gBoard.clockMs + 10 - triggerMs)));
  }
  run(10000, rebooted::loop);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 4u);
  for (const auto &event : events) {
    CHECK_EQ(field(event, "ts_ms"), std::to_string(EPOCH_MS + triggerMs));
  }
  CHECK_EQ(gBoard.toMega, ackFor(1) + ackFor(2) + ackFor(3) + ackFor(4));
}

void blockedConnectLosesNothing() {
  bootOnline();
  gBoard.losePublishes = 1;
  gBoard.connectBlocksMs = 23000;
  const uint64_t triggerMs = gBoard.clockMs + 10 - 5000;
  // Four full outbox slots. The first copy of each fails; the rest pile up in the UART.
  for (uint32_t i = 0; i < 10; i++) {
    for (uint32_t seq = 1; seq <= 4; seq++) {
      send(eventLine(seq, 5000 + i * 1000), i * 1000);
    }
  }
  run(60000);
  CHECK_EQ(gBoard.uartLostBytes, 0u);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 4u);
  for (const auto &event : events) {
    CHECK_EQ(field(event, "ts_ms"), std::to_string(EPOCH_MS + triggerMs));
  }
}

void lineReadLateKeepsItsTriggerTime() {
  gBoard.bootEpochMs = EPOCH_MS;
  gBoard.connectBlocksMs = 15000;
  gBoard.clockMs = 100000;
  board::setup();
  // The whole series arrives while the first connect blocks loop().
  const uint64_t triggerMs = gBoard.clockMs + 1000 - 5000;
  for (uint32_t i = 0; i < 10; i++) {
    send(eventLine(1, 5000 + i * 1000), 1000 + i * 1000);
  }
  run(30000);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 1u);
  const uint64_t reported = std::stoull(field(events.at(0), "ts_ms")) - EPOCH_MS;
  CHECK(reported >= triggerMs);
  CHECK(reported - triggerMs < 7000);
}

void unsyncedClockSendsZero() {
  board::setup();
  run(5000);
  send(eventLine(1, 5000));
  run(10);
  CHECK_EQ(field(received(EVENTS).at(0), "ts_ms"), "0");
}

void clockSyncedBetweenCrashAndPublish() {
  gBoard.wifiUp = false;
  board::setup();
  run(10000);
  const uint64_t triggerMs = gBoard.clockMs + 10 - 5000;
  send(eventLine(1, 5000));
  run(60000);
  gBoard.bootEpochMs = EPOCH_MS;
  gBoard.wifiUp = true;
  run(5000);
  CHECK_EQ(field(received(EVENTS).at(0), "ts_ms"), std::to_string(EPOCH_MS + triggerMs));
}

void legacyLineIsPublishedWithoutAck() {
  bootOnline();
  send("EVT,12,CRASH_CONFIRMED,1,-6.248718,106.840957,842,0.00,3.214");
  run(10);
  CHECK_EQ(received(EVENTS).size(), 1u);
  CHECK_EQ(gBoard.toMega, "");
}

void damagedLinesAreIgnored() {
  bootOnline();
  std::string damaged = eventLine(1, 5000);
  damaged[20] = '9';
  send(damaged);
  send("GPS,1,1,-6.248718,106.840957,842");
  run(1000);
  CHECK_EQ(gBoard.messages.size(), 1u);
  CHECK_EQ(gBoard.toMega, "");
}

void statusFollowsTheMegaAtOnce() {
  bootOnline();
  const auto expectStatus = [](size_t count, const char *mega, const char *sensor, const char *gps) {
    run(10);
    const auto all = received(STATUS);
    CHECK_EQ(all.size(), count);
    CHECK(all.back().retained);
    CHECK_EQ(field(all.back(), "online"), "1");
    CHECK_EQ(field(all.back(), "mega"), mega);
    CHECK_EQ(field(all.back(), "sensor"), sensor);
    CHECK_EQ(field(all.back(), "gps"), gps);
  };
  expectStatus(1, "0", "0", "0");
  send(withChecksum("HLT,1,0"));
  expectStatus(2, "1", "1", "0");
  send(withChecksum("HLT,1,0"));
  expectStatus(2, "1", "1", "0");
  send(withChecksum("HLT,1,1"));
  expectStatus(3, "1", "1", "1");
  send(withChecksum("HLT,0,1"));
  expectStatus(4, "1", "0", "1");
  run(29950);
  CHECK_EQ(field(received(STATUS).back(), "mega"), "1");
  run(100);
  CHECK_EQ(field(received(STATUS).back(), "mega"), "0");
  CHECK_EQ(field(received(STATUS).back(), "sensor"), "0");
}

void changeWhileOfflineIsReportedOnReconnect() {
  bootOnline();
  send(withChecksum("HLT,1,1"));
  run(10);
  gBoard.losePublishes = 1;
  send(withChecksum("HLT,0,1"));
  run(10000);
  CHECK_EQ(field(received(STATUS).back(), "sensor"), "0");
}

void heartbeatEvery30Seconds() {
  bootOnline();
  run(90000);
  const auto all = received(STATUS);
  CHECK_EQ(all.size(), 4u);
  for (size_t i = 1; i < all.size(); i++) {
    CHECK(all[i].atMs - all[i - 1].atMs <= 30010);
  }
}

void wifiGetsTimeToAssociate() {
  gBoard.wifiUp = false;
  board::setup();
  run(29000);
  CHECK_EQ(gBoard.wifiBeginsMs.size(), 1u);
  run(62000);
  CHECK_EQ(gBoard.wifiBeginsMs.size(), 4u);
  CHECK_EQ(gBoard.connects, 0);
  gBoard.wifiUp = true;
  run(100000);
  CHECK_EQ(gBoard.wifiBeginsMs.size(), 4u);
  // After a drop, too, the driver gets its time to reconnect by itself.
  gBoard.wifiUp = false;
  run(29000);
  CHECK_EQ(gBoard.wifiBeginsMs.size(), 4u);
}

void identityAndWill() {
  bootOnline();
  CHECK_EQ(gBoard.clientId, "resqpack-esp32-01-332211");
  CHECK_EQ(gBoard.willTopic, STATUS);
  CHECK_EQ(gBoard.willPayload, "{\"device\":\"resqpack-esp32-01\",\"online\":0}");
  CHECK(gBoard.willRetained);
  CHECK(gBoard.keepAliveS >= 15 && gBoard.keepAliveS <= 30);
}

void millisWraparound() {
  // Boot so that millis() wraps while an event waits for the network.
  gBoard.clockMs = (1ULL << 32) - 60000;
  bootOnline();
  send(withChecksum("HLT,1,1"));
  run(10);
  gBoard.wifiUp = false;
  const uint64_t triggerMs = gBoard.clockMs + 10 - 5000;
  send(eventLine(1, 5000));
  run(100000);
  CHECK(gBoard.clockMs >> 32 == 1);
  CHECK(gBoard.wifiBeginsMs.size() <= 5);
  gBoard.wifiUp = true;
  run(10000);
  const auto events = received(EVENTS);
  CHECK_EQ(events.size(), 1u);
  CHECK_EQ(field(events.at(0), "ts_ms"), std::to_string(EPOCH_MS + triggerMs));
  CHECK_EQ(gBoard.toMega, ackFor(1));
  CHECK_EQ(field(received(STATUS).back(), "mega"), "0");
  const size_t before = received(STATUS).size();
  run(60000);
  CHECK_EQ(received(STATUS).size(), before + 2);
}

}  // namespace

int main() {
  const Test tests[] = {
      {"an event is published and acknowledged", eventIsPublishedAndAcked},
      {"no ACK before the broker confirms", noAckBeforeBrokerConfirms},
      {"a lost confirmation repeats the same event", lostConfirmationRepeatsTheSameEvent},
      {"resends are not published twice", resendsAreNotPublishedTwice},
      {"a published event is acknowledged again offline", publishedEventIsReackedWhileOffline},
      {"ten minutes without WiFi", tenMinutesWithoutWiFi},
      {"a reset with events queued loses nothing", resetWithEventsQueued},
      {"a blocked connect loses nothing", blockedConnectLosesNothing},
      {"a line read late keeps its trigger time", lineReadLateKeepsItsTriggerTime},
      {"an unsynced clock sends 0", unsyncedClockSendsZero},
      {"clock synced between crash and publish", clockSyncedBetweenCrashAndPublish},
      {"a line without checksum is published, not acknowledged", legacyLineIsPublishedWithoutAck},
      {"damaged lines are ignored", damagedLinesAreIgnored},
      {"status follows the Mega at once", statusFollowsTheMegaAtOnce},
      {"a change while offline is reported on reconnect", changeWhileOfflineIsReportedOnReconnect},
      {"heartbeat every 30 seconds", heartbeatEvery30Seconds},
      {"WiFi gets time to associate", wifiGetsTimeToAssociate},
      {"identity and last will", identityAndWill},
      {"millis() wraparound", millisWraparound},
  };
  return runTests(tests);
}
