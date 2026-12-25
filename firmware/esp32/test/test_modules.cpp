// Tests of the modules that need no board: wire format, queue and payloads.
#include <cstring>
#include <fstream>
#include <vector>

#include "bridge_line.hpp"
#include "bridge_text.hpp"
#include "check.hpp"
#include "event_queue.hpp"
#include "payload.hpp"

namespace {

std::string gVectorsPath;

BridgeLineType parse(const std::string &line, BridgeEvent &event) {
  BridgeHealth health = {false, false};
  return parseBridgeLine(line.c_str(), event, health);
}

BridgeLineType parse(const std::string &line) {
  BridgeEvent event = {};
  return parse(line, event);
}

BridgeEvent makeEvent(uint32_t seq, uint32_t receivedMs = 0, uint32_t sinceMs = 5000) {
  BridgeEvent event = {};
  CHECK(parse(eventLine(seq, sinceMs), event) == BridgeLineType::Event);
  event.receivedMs = receivedMs;
  return event;
}

std::vector<std::string> readLines(const std::string &bytes) {
  BridgeLineReader reader;
  std::vector<std::string> lines;
  for (const char c : bytes) {
    if (reader.push(c)) {
      lines.push_back(reader.line());
    }
  }
  return lines;
}

void vectorsFile() {
  std::ifstream file(gVectorsPath);
  CHECK(file.is_open());
  std::map<std::string, int> seen;
  std::string row;
  while (std::getline(file, row)) {
    if (row.empty() || row[0] == '#') {
      continue;
    }
    const size_t space = row.find(' ');
    const std::string verdict = row.substr(0, space);
    const std::string line = row.substr(space + 1);
    seen[verdict]++;

    if (line.rfind("ACK,", 0) == 0) {
      // The one line this side writes. It must come out byte for byte.
      char ack[ACK_LINE_SIZE];
      formatAck(static_cast<uint32_t>(std::stoul(line.substr(4))), ack);
      CHECK_EQ(std::string(ack), line + "\n");
      continue;
    }

    BridgeEvent event = {};
    const bool accepted = parse(line, event) != BridgeLineType::Invalid;
    if (accepted != (verdict != "bad")) {
      std::cerr << "vector: " << row << std::endl;
    }
    CHECK_EQ(accepted, verdict != "bad");
  }
  CHECK(seen["ok"] > 0 && seen["bad"] > 0);
  CHECK_EQ(seen.size(), 2u);
}

void eventFields() {
  BridgeEvent event = {};
  CHECK(parse(withChecksum("EVT,4294967295,MANUAL,1,-6.248718,106.840957,842,0.00,7.214,7010"), event) ==
        BridgeLineType::Event);
  CHECK_EQ(event.seq, 4294967295u);
  CHECK_EQ(std::string(event.eventType), "MANUAL");
  CHECK(event.valid);
  CHECK_EQ(event.lat, -6.248718);
  CHECK_EQ(event.lon, 106.840957);
  CHECK_EQ(event.ageMs, 842u);
  CHECK_EQ(event.accelG, 7.214);
  CHECK_EQ(event.sinceMs, 7010u);
}

void healthFields() {
  BridgeEvent event = {};
  BridgeHealth health = {false, false};
  CHECK(parseBridgeLine(withChecksum("HLT,0,1").c_str(), event, health) == BridgeLineType::Health);
  CHECK(!health.sensorOk);
  CHECK(health.gpsFix);
  CHECK(parseBridgeLine(withChecksum("HLT,1,0").c_str(), event, health) == BridgeLineType::Health);
  CHECK(health.sensorOk);
  CHECK(!health.gpsFix);
  CHECK(parse(withChecksum("HLT,2,0")) == BridgeLineType::Invalid);
  CHECK(parse(withChecksum("HLT,1")) == BridgeLineType::Invalid);
  CHECK(parse("HLT,1,1") == BridgeLineType::Invalid);
}

// All of these carry a correct checksum, so only the number parsing can reject them.
void badNumbersRejected() {
  const std::string good[] = {"65537", "MANUAL", "1", "-6.2", "106.8", "842", "0.00", "7.214", "7010"};
  const auto lineWith = [&](size_t index, const std::string &value) {
    std::string body = "EVT";
    for (size_t i = 0; i < 9; i++) {
      body += "," + (i == index ? value : good[i]);
    }
    return withChecksum(body);
  };
  CHECK(parse(lineWith(0, good[0])) == BridgeLineType::Event);

  for (const size_t index : {3u, 4u, 6u, 7u}) {
    for (const char *value : {"nan", "NAN", "inf", "-inf", "ovf", "", "-", ".", "1.", ".5", "1e5", "0x10", "+1", " 1",
                              "1 ", "1.2.3", "--1", "123456789012345678901"}) {
      CHECK(parse(lineWith(index, value)) == BridgeLineType::Invalid);
    }
  }
  for (const size_t index : {0u, 5u, 8u}) {
    for (const char *value : {"", "-1", "+1", " 1", "1.0", "1x", "4294967296", "99999999999"}) {
      CHECK(parse(lineWith(index, value)) == BridgeLineType::Invalid);
    }
  }
  for (const char *value : {"", "2", "-1", "01", "true"}) {
    CHECK(parse(lineWith(2, value)) == BridgeLineType::Invalid);
  }
}

void offEarthPositionIsNotValid() {
  for (const char *position : {"90.1,0.0", "-90.1,0.0", "0.0,180.1", "0.0,-180.1", "99999999999999999999,0.0"}) {
    BridgeEvent event = {};
    CHECK(parse(withChecksum(std::string("EVT,1,MANUAL,1,") + position + ",0,0.00,1.0,0"), event) ==
          BridgeLineType::Event);
    CHECK(!event.valid);
  }
  BridgeEvent event = {};
  CHECK(parse(withChecksum("EVT,1,MANUAL,1,-90.0,180.0,0,0.00,1.0,0"), event) == BridgeLineType::Event);
  CHECK(event.valid);
}

void singleByteErrorsRejected() {
  const std::string line = eventLine(65537, 7010);
  for (size_t i = 0; i < line.size(); i++) {
    for (int bit = 0; bit < 7; bit++) {
      std::string damaged = line;
      damaged[i] = static_cast<char>(damaged[i] ^ (1 << bit));
      CHECK(parse(damaged) == BridgeLineType::Invalid);
    }
  }
}

// The same bit flipped in two bytes leaves an XOR unchanged.
void doubleBitErrorsRejected() {
  const std::string line = eventLine(65537, 7010);
  const size_t star = line.find('*');
  for (size_t i = 0; i < star; i++) {
    for (size_t j = i + 1; j < star; j++) {
      std::string damaged = line;
      damaged[i] = static_cast<char>(damaged[i] ^ 1);
      damaged[j] = static_cast<char>(damaged[j] ^ 1);
      CHECK(parse(damaged) == BridgeLineType::Invalid);
    }
  }
}

void checksumIsRequired() {
  const std::string line = eventLine(65537, 7010);
  CHECK(parse(line) == BridgeLineType::Event);
  CHECK(parse(line.substr(0, line.find('*'))) == BridgeLineType::Invalid);
  CHECK(parse("EVT,12,CRASH_CONFIRMED,1,-6.248718,106.840957,842,0.00,3.214") == BridgeLineType::Invalid);
}

void readerSplitsLines() {
  const std::vector<std::string> lines = readLines("one\r\n\n\r\ntwo\nunfinished");
  CHECK_EQ(lines.size(), 2u);
  CHECK_EQ(lines.at(0), "one");
  CHECK_EQ(lines.at(1), "two");
}

void readerDropsOverlongLineWhole() {
  // The tail is itself a valid line, and must still not be read as one.
  const std::string event = eventLine(1, 0);
  const std::vector<std::string> lines =
      readLines(std::string(BRIDGE_LINE_SIZE - 1, 'x') + event + "\n" + eventLine(2, 0) + "\n");
  CHECK_EQ(lines.size(), 1u);
  CHECK_EQ(lines.at(0), eventLine(2, 0));

  const std::string longest(BRIDGE_LINE_SIZE - 1, 'x');
  CHECK_EQ(readLines(longest + "\n").size(), 1u);
  CHECK_EQ(readLines(longest + "x\n").size(), 0u);
}

void readerDropsLineWithNoise() {
  for (const char noise : {'\0', '\x07', '\x7f', '\xff'}) {
    const std::vector<std::string> lines = readLines("EVT," + std::string(1, noise) + "1\nnext\n");
    CHECK_EQ(lines.size(), 1u);
    CHECK_EQ(lines.at(0), "next");
  }
}

void queueKeepsOrder() {
  EventQueue queue;
  CHECK(queue.front() == nullptr);
  queue.markFrontPublished();
  CHECK_EQ(queue.size(), 0u);
  // Enough rounds to go around the ring more than once.
  for (uint32_t seq = 1; seq <= 60; seq += 2) {
    CHECK(queue.add(makeEvent(seq)) == EnqueueResult::Queued);
    CHECK(queue.add(makeEvent(seq + 1)) == EnqueueResult::Queued);
    CHECK_EQ(queue.front()->seq, seq);
    queue.markFrontPublished();
    CHECK_EQ(queue.front()->seq, seq + 1);
    queue.markFrontPublished();
  }
  CHECK_EQ(queue.size(), 0u);
  CHECK_EQ(queue.dropped(), 0u);
}

void queueDropsOldestWhenFull() {
  EventQueue queue;
  for (uint32_t seq = 1; seq <= EVENT_QUEUE_CAPACITY + 2; seq++) {
    CHECK(queue.add(makeEvent(seq)) == EnqueueResult::Queued);
  }
  CHECK_EQ(queue.size(), EVENT_QUEUE_CAPACITY);
  CHECK_EQ(queue.dropped(), 2u);
  CHECK_EQ(queue.front()->seq, 3u);
  // A dropped event was never published, so its resend must get back in.
  CHECK(queue.add(makeEvent(1)) == EnqueueResult::Queued);
}

void queueRecognisesResends() {
  EventQueue queue;
  CHECK(queue.add(makeEvent(1)) == EnqueueResult::Queued);
  CHECK(queue.add(makeEvent(2)) == EnqueueResult::Queued);
  CHECK(queue.add(makeEvent(2)) == EnqueueResult::AlreadyQueued);
  CHECK_EQ(queue.size(), 2u);
  queue.markFrontPublished();
  CHECK(queue.add(makeEvent(1)) == EnqueueResult::AlreadyPublished);
  CHECK_EQ(queue.size(), 1u);
}

void queueRemembersLast16Published() {
  EventQueue queue;
  for (uint32_t seq = 1; seq <= 17; seq++) {
    queue.add(makeEvent(seq));
    queue.markFrontPublished();
  }
  for (uint32_t seq = 2; seq <= 17; seq++) {
    CHECK(queue.add(makeEvent(seq)) == EnqueueResult::AlreadyPublished);
  }
  CHECK(queue.add(makeEvent(1)) == EnqueueResult::Queued);
  // Unused memory slots hold 0, which must not pass for a published number.
  EventQueue fresh;
  CHECK(fresh.add(makeEvent(0)) == EnqueueResult::Queued);
}

void resendCorrectsLateReceipt() {
  EventQueue queue;
  // Sent 5 s after the trigger, but read out of the UART buffer 3 s late.
  queue.add(makeEvent(1, 100000, 5000));
  // Read on time: 9 s after the trigger, which was therefore at 92000 and not 95000.
  queue.add(makeEvent(1, 101000, 9000));
  CHECK_EQ(queue.front()->receivedMs - queue.front()->sinceMs, 92000u);
  // A later copy that is itself late must not undo that.
  queue.add(makeEvent(1, 110000, 12000));
  CHECK_EQ(queue.front()->receivedMs - queue.front()->sinceMs, 92000u);
}

void triggerTime() {
  const uint64_t now = 1800000000000ULL;
  CHECK_EQ(triggerEpochMs(makeEvent(1, 10000, 5000), 610000, now), now - 605000);
  CHECK_EQ(triggerEpochMs(makeEvent(1, 10000, 5000), 610000, 5000), 0u);
  CHECK_EQ(triggerEpochMs(makeEvent(1, 10000, 5000), 610000, MIN_VALID_EPOCH_MS - 1), 0u);
  // Received 1 s before millis() wrapped, published 2 s after.
  CHECK_EQ(triggerEpochMs(makeEvent(1, UINT32_MAX - 999, 5000), 2000, now), now - 8000);
}

void eventJson() {
  char json[EVENT_JSON_SIZE];
  buildEventJson("vest-1", makeEvent(65537, 84213), 1754236800000ULL, json, sizeof(json));
  CHECK_EQ(std::string(json),
           "{\"device\":\"vest-1\",\"seq\":65537,\"event\":\"CRASH_CONFIRMED\",\"valid\":1,\"lat\":-6.248718,"
           "\"lon\":106.840957,\"ts_ms\":1754236800000,\"received_ms\":84213,\"age_ms\":842,\"accel_g\":7.214}");
  CHECK_EQ(parseFlatJson(json).size(), 10u);
}

void longestPayloadsFit() {
  const std::string device(MAX_DEVICE_ID_LENGTH, 'd');
  const std::string decimal = "-9999999999999999999";  // The longest number that the parser lets through.
  BridgeEvent event = {};
  CHECK(parse(withChecksum("EVT,4294967295,CRASH_CONFIRMED,1," + decimal + "," + decimal + ",4294967295,0.00," +
                           decimal + ",4294967295"),
              event) == BridgeLineType::Event);
  event.receivedMs = UINT32_MAX;
  char json[EVENT_JSON_SIZE];
  buildEventJson(device.c_str(), event, UINT64_MAX, json, sizeof(json));
  CHECK_EQ(parseFlatJson(json).size(), 10u);

  const GatewayStatus status = {true, EVENT_QUEUE_CAPACITY, UINT32_MAX, UINT32_MAX, true, true, true};
  char statusJson[STATUS_JSON_SIZE];
  buildStatusJson(device.c_str(), status, statusJson, sizeof(statusJson));
  CHECK_EQ(parseFlatJson(statusJson).size(), 9u);
}

void statusJson() {
  const GatewayStatus status = {true, 3, 2, 84213, true, false, true};
  char json[STATUS_JSON_SIZE];
  buildStatusJson("vest-1", status, json, sizeof(json));
  CHECK_EQ(std::string(json),
           "{\"device\":\"vest-1\",\"online\":1,\"wifi\":1,\"queue\":3,\"dropped\":2,\"uptime_ms\":84213,"
           "\"mega\":1,\"sensor\":0,\"gps\":1}");
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "usage: test_modules <protocol-vectors.txt>" << std::endl;
    return 2;
  }
  gVectorsPath = argv[1];

  const Test tests[] = {
      {"protocol vectors", vectorsFile},
      {"event fields", eventFields},
      {"health fields", healthFields},
      {"bad numbers are rejected", badNumbersRejected},
      {"a position off the earth is not marked valid", offEarthPositionIsNotValid},
      {"single bit errors are rejected", singleByteErrorsRejected},
      {"double bit errors are rejected", doubleBitErrorsRejected},
      {"a checksum is required", checksumIsRequired},
      {"reader splits lines", readerSplitsLines},
      {"reader drops an overlong line whole", readerDropsOverlongLineWhole},
      {"reader drops a line with noise in it", readerDropsLineWithNoise},
      {"queue keeps order", queueKeepsOrder},
      {"queue drops the oldest when full", queueDropsOldestWhenFull},
      {"queue recognises resends", queueRecognisesResends},
      {"queue remembers the last 16 published", queueRemembersLast16Published},
      {"a resend corrects a late receipt", resendCorrectsLateReceipt},
      {"trigger time", triggerTime},
      {"event JSON", eventJson},
      {"the longest payloads fit", longestPayloadsFit},
      {"status JSON", statusJson},
  };
  return runTests(tests);
}
