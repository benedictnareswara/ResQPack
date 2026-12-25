// The real Mega and ESP32 firmware talk over a UART that loses and flips bits, while the
// broker comes and goes and the ESP32 keeps resetting. Whatever the Mega confirmed has
// to reach the broker, unaltered. Seeds are fixed, so a failure can be repeated.
#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>

#include "board.hpp"

namespace {

constexpr uint64_t EPOCH_MS = 1800000000000ULL;
constexpr uint32_t ROUGH_MS = 300000;
constexpr uint32_t CALM_MS = 60000;  // time to deliver what is left
// A blocked network call can delay the reading of a line, and with it the time of the
// trigger, by the MQTT timeout.
constexpr int64_t MAX_LATE_MS = 6000;

struct Cable {
  const char *name;
  double lossPerByte;
  double flipPerByte;
};

struct Event {
  std::string type, lat, lon, accelG;
  int64_t triggerMs;
  int published = 0;
};

struct Totals {
  int events = 0, damagedBytes = 0, resets = 0, lost = 0, altered = 0;
};

template <typename Board>
class Loaded {
 public:
  explicit Loaded(const char *path) : path_(path) { load(); }
  ~Loaded() { dlclose(handle_); }
  void reset() {
    dlclose(handle_);
    load();
  }
  const Board *operator->() const { return board_; }

 private:
  void load() {
    handle_ = dlopen(path_, RTLD_NOW | RTLD_LOCAL);
    board_ = handle_ == nullptr ? nullptr : static_cast<const Board *>(dlsym(handle_, "board"));
    if (board_ == nullptr) {
      std::fprintf(stderr, "%s\n", dlerror());
      std::exit(2);
    }
  }
  const char *path_;
  void *handle_ = nullptr;
  const Board *board_ = nullptr;
};

// The value of a field in the event JSON.
std::string value(const std::string &json, const std::string &name) {
  const size_t start = json.find("\"" + name + "\":") + name.size() + 3;
  return json.substr(start, json.find_first_of(",}", start) - start);
}

void noteConfirmed(const std::string &line, int64_t nowMs, std::map<std::string, Event> &events) {
  char seq[12], type[20], lat[16], lon[16], accelG[16];
  long sinceMs = 0;
  if (std::sscanf(line.c_str(), "EVT,%11[^,],%19[^,],1,%15[^,],%15[^,],%*[^,],0.00,%15[^,],%ld*", seq,
                  type, lat, lon, accelG, &sinceMs) == 6) {
    events.insert({seq, {type, lat, lon, accelG, nowMs - sinceMs}});
  }
}

bool matches(const std::string &json, const Event &event) {
  const int64_t lateMs = std::stoll(value(json, "ts_ms")) - static_cast<int64_t>(EPOCH_MS) - event.triggerMs;
  return value(json, "event") == "\"" + event.type + "\"" && value(json, "valid") == "1" &&
         value(json, "lat") == event.lat && value(json, "lon") == event.lon &&
         value(json, "accel_g") == event.accelG && lateMs >= -2 && lateMs <= MAX_LATE_MS;
}

void run(const Cable &cable, unsigned seed, const char *megaPath, const char *esp32Path, Totals &totals) {
  std::mt19937 random(seed);
  const auto chance = [&](double p) { return random() < p * 4294967296.0; };

  Loaded<MegaBoard> mega(megaPath);
  Loaded<Esp32Board> esp32(esp32Path);
  mega->boot();
  esp32->boot(EPOCH_MS);
  uint64_t esp32BootMs = 0;

  std::map<std::string, Event> events;  // by seq
  std::vector<std::string> published;
  std::string toMega, line;
  bool brokerUp = true;
  int buttonMs = 0;

  for (uint64_t nowMs = 0; nowMs < ROUGH_MS + CALM_MS; nowMs++) {
    const bool rough = nowMs < ROUGH_MS;
    const auto overCable = [&](const std::string &sent) {
      std::string arrives;
      for (char c : sent) {
        if (rough && chance(cable.lossPerByte)) {
          totals.damagedBytes++;
          continue;
        }
        if (rough && chance(cable.flipPerByte)) {
          totals.damagedBytes++;
          c = static_cast<char>(c ^ 1 << random() % 8);
        }
        arrives += c;
      }
      return arrives;
    };

    if (rough && chance(1 / 30000.0)) {
      esp32.reset();
      esp32->boot(EPOCH_MS + nowMs);
      esp32BootMs = nowMs;
      totals.resets++;
    }
    brokerUp = !rough || brokerUp != chance(1 / 15000.0);
    buttonMs = buttonMs > 0 ? buttonMs - 1 : (rough && chance(1 / 45000.0) ? 100 : 0);

    const std::string sent = mega->step(toMega, buttonMs > 0, rough && chance(1 / 60000.0));
    for (const char c : sent) {
      line += c;
      if (c == '\n') {
        noteConfirmed(line, static_cast<int64_t>(nowMs), events);
        line.clear();
      }
    }
    for (const char c : overCable(sent)) {
      esp32->receive(c);
    }
    toMega = overCable(
        esp32->step(nowMs - esp32BootMs + 1, brokerUp, rough && chance(1 / 1000.0), published));
  }

  for (const std::string &json : published) {
    const auto event = events.find(value(json, "seq"));
    if (event == events.end() || !matches(json, event->second)) {
      std::printf("    seed %u, altered: %s\n", seed, json.c_str());
      totals.altered++;
    } else {
      event->second.published++;
    }
  }
  for (const auto &[seq, event] : events) {
    if (event.published == 0) {
      std::printf("    seed %u, lost: seq %s\n", seed, seq.c_str());
      totals.lost++;
    }
  }
  totals.events += static_cast<int>(events.size());
}

}  // namespace

int main(int argc, char **argv) {
  if (argc != 3) {
    std::fprintf(stderr, "usage: test_link <mega.so> <esp32.so>\n");
    return 2;
  }
  constexpr Cable CABLES[] = {{"good cable", 0, 0}, {"noisy cable", 0.003, 0.003}, {"bad cable", 0.01, 0.03}};
  constexpr unsigned SEEDS = 25;

  bool failed = false;
  for (const Cable &cable : CABLES) {
    Totals totals;
    for (unsigned seed = 1; seed <= SEEDS; seed++) {
      run(cable, seed, argv[1], argv[2], totals);
    }
    const bool ok = totals.events > 0 && totals.resets > 0 && totals.lost == 0 && totals.altered == 0;
    std::printf("%s  %s: %d events, %d damaged bytes, %d ESP32 resets, %d lost, %d altered\n",
                ok ? "ok  " : "FAIL", cable.name, totals.events, totals.damagedBytes, totals.resets,
                totals.lost, totals.altered);
    failed |= !ok;
  }
  return failed ? 1 : 0;
}
