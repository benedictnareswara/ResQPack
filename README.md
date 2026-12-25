# ResQPack

A wearable crash detector for motorcyclists. An Arduino Mega watches for an impact and then for a rider
who is down or not moving, gives them five seconds to cancel, and sends the crash with its GPS position
through an ESP32 to a live browser dashboard that anyone can watch from anywhere.

> **Prototype.** The crash rule has been tested against simulated motion, not real crashes. Do not rely
> on it for your safety.

![C++](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=cplusplus&logoColor=white)
![PlatformIO](https://img.shields.io/badge/PlatformIO-Mega%202560%20%7C%20ESP32-FF7F00?logo=platformio&logoColor=white)
![React](https://img.shields.io/badge/React-19-61DAFB?logo=react&logoColor=black)
![Vite](https://img.shields.io/badge/Vite-7-646CFF?logo=vite&logoColor=white)
![Leaflet](https://img.shields.io/badge/Leaflet-1.9-199900?logo=leaflet&logoColor=white)
![MQTT](https://img.shields.io/badge/MQTT-QoS%201%20retained-660066?logo=mqtt&logoColor=white)
![License](https://img.shields.io/badge/License-MIT-blue)

**[Open the live dashboard →](https://benedictnareswara.github.io/ResQPack/)**

The dashboard is deployed and real: it connects to the same public MQTT broker the vest publishes
to. With no vest nearby there is nothing to show, so open **Settings → Demo** and publish a test
alert to watch the full arrival path — toast, siren, map marker, incident panel and the elapsed
clock — without any hardware.

![ResQPack dashboard moments after an impact](docs/media/dashboard.png)

<!-- A 10-15s screen recording of an alert arriving belongs here:
     ![An alert arriving](docs/media/demo.gif) -->

## The problem

A rider who comes off alone can be unconscious thirty metres into a ditch, invisible from the road,
with nobody aware anything happened. Phone-based crash detection assumes the phone survived the
impact, has signal, and was not in a jacket pocket now lying somewhere else. ResQPack puts the
detection in the vest and the alert on somebody else's screen, so the person who can send help
finds out without the rider doing anything.

## How it works

```mermaid
flowchart LR
    MPU["MPU6050<br/>accelerometer"]
    GPS["NEO-6M<br/>GPS"]
    MEGA["Arduino Mega 2560<br/>200 Hz sampling · crash rule · safety FSM"]
    ESP["ESP32<br/>WiFi/MQTT gateway · store-and-forward"]
    WEB["Browser dashboard<br/>React · Leaflet"]

    MPU -- "bit-banged I²C" --> MEGA
    GPS -- "NMEA @ 9600" --> MEGA
    MEGA -- "checksummed lines over UART" --> ESP
    ESP -- "acknowledged once published" --> MEGA
    ESP -- "JSON over MQTT, QoS 1 retained" --> WEB
```

| Tier | Owns | Why it is separate |
|---|---|---|
| Mega 2560 | Sampling, crash detection, the alert state machine, the buzzer and the cancel button | Hard-real-time work with no network stack in the way. It decides what counts as a crash, and nothing downstream second-guesses it. |
| ESP32 | WiFi, MQTT, NTP, queueing | Networking is the part that fails. Isolating it means a dropped hotspot cannot stall the sampling loop, and the queue drains when the link returns. |
| Public MQTT broker | Fan-out | A phone hotspot has no port forwarding and no stable address. Both sides connect *out* to a broker, so the watcher can be on any network anywhere. |
| Browser dashboard | Presentation, triage, history | The only tier a person looks at, and the only one that decides what an un-located alert should show. |

Both message formats are documented in [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Key features

- **An impact alone never raises the alarm.** A speed bump can hit harder than a low-side fall, so the
  vest looks at what follows: a rider who ends up 60° or more from their riding posture, or who does not
  move after a hard hit. The rule, its sources and its known misses are in
  [docs/DETECTION.md](docs/DETECTION.md).
- **Five seconds to say "I'm fine."** Every alert, from the sensor or the vest button, opens a 5-second
  countdown with the buzzer on. A press cancels it and nothing is sent.
- **A crash is resent until the broker has it.** The Mega keeps each event until the ESP32 reports that
  the broker confirmed it, so a dead zone or an ESP32 restart does not lose it. Each line carries a
  CRC-16, so a garbled position is dropped and sent again.
- **It says when it is blind.** If the accelerometer fails, the vest chirps, retries every second, and
  the dashboard shows "Crash sensor not working" instead of a reassuring "Online".
- **An alarm that waits for someone.** The dashboard's siren repeats until it is acknowledged, and a
  page reload does not silence it.
- **No `Wire.h`.** I²C is hand-rolled open-drain on the Mega's port registers, with nine-pulse bus
  recovery. A stuck sensor cannot hang the vest.
- **Nothing third-party at runtime.** The dashboard contacts only the broker and the map tile server.

## Engineering decisions

**The reported g-force is the peak of the impact, not the live reading.** The event goes out seconds
later, when the accelerometer reads 1 g lying in the gravel. The number is meant to describe the impact.

**Event numbers survive a restart.** The Mega once counted from 0 after every power-up, and the
dashboard remembers which numbers it has seen, so the first crash after a restart was silently treated
as old. A boot counter in EEPROM now makes each number unique, and the dashboard also checks the time
before it calls anything a duplicate.

**Only the dashboard knows where to put an un-located alert.** The gateway forwards coordinates
exactly as the Mega sent them: the last known fix if one has gone stale, `0,0` if the device has
never had one, with `valid = 0` saying the position is not a measurement. What to display instead
is an operator setting in the dashboard, editable at runtime and persisted locally. Putting a
fallback in firmware too would give one decision two owners, and reflashing to move a pin is a bad
trade.

**Opening the dashboard must not raise a false alarm, and must not hide a fresh one.** The broker replays
the last incident to every browser that connects. If it is more than ten minutes old it fills the lists
without a sound. If it is recent and nobody has seen it, it alarms.

**The alert UI exists at every width.** The mobile sheet and bottom bar are present in the DOM on
desktop too, hidden by CSS, so crossing the 900 px breakpoint mid-alert never remounts them. Below
that width the panels float *over* the map rather than replacing it, because hiding a Leaflet map's
ancestor makes it cache a 0×0 size and come back grey.

<p align="center">
  <img src="docs/media/mobile.png" width="260"
       alt="The same alert on a phone, with the incident sheet floating over the map">
</p>

## Repository layout

```
ResQPack/
├── dashboard/           Vite + React + Leaflet operator dashboard (the live app)
├── firmware/
│   ├── mega/            Arduino Mega 2560: sensors, crash rule, safety FSM
│   ├── esp32/           ESP32: WiFi, MQTT, NTP, store-and-forward queue
│   └── link-test/       Both firmwares talking over a simulated bad cable
├── docs/
│   ├── ARCHITECTURE.md  Module responsibilities and the invariants that hold it together
│   ├── DETECTION.md     The crash rule, its sources and its known limits
│   ├── PROTOCOL.md      Both wire contracts, field by field
│   ├── HARDWARE.md      Pin map and wiring diagram
│   ├── SETUP.md         Zero to flashed, including toolchain and USB drivers
│   └── DEMO.md          Runbook for demoing over a phone hotspot
└── .github/workflows/   Tests, firmware builds, Pages deployment
```

## Getting started

### Dashboard

```bash
cd dashboard
npm install
npm run dev
```

It opens on <http://localhost:5173> and needs no hardware: use **Settings → Demo** to publish test
alerts to the broker. Copy `.env.example` to `.env` to point it at a different broker or namespace.

### Firmware

You need [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html).
[docs/SETUP.md](docs/SETUP.md) covers toolchain install, USB-serial drivers and the wiring
gotchas in full.

```bash
# Mega 2560 — sensors and crash detection
cd firmware/mega && pio run -t upload

# ESP32 — network gateway
cd firmware/esp32
cp secrets.ini.example secrets.ini     # then fill in your 2.4 GHz WiFi and a device id
pio run -t upload
```

`secrets.ini` is gitignored and WiFi credentials never belong in `platformio.ini`, which is
committed. The ESP32 has no 5 GHz radio, so an iPhone hotspot needs **Maximize Compatibility**.

Flash both boards from the same version: they acknowledge each other's messages.

### Tests

```bash
make -C firmware/mega/test     # real Mega firmware against a simulated sensor
make -C firmware/esp32/test    # real gateway against a simulated network
make -C firmware/link-test     # both, over a UART that corrupts bytes
cd dashboard && npm test
```

The firmware tests need `make` and GCC, no boards. On macOS `g++` is really Clang, so install GCC and
pass it, for example `make CXX=g++-14 -C firmware/mega/test`.

### Hardware

Arduino Mega 2560, MPU6050, NEO-6M GPS, ESP32 dev board, 5 V → 3.3 V level shifter on the UART
line, buzzer, normally-open push button. Pin map and diagram in
[docs/HARDWARE.md](docs/HARDWARE.md).

## Protocol at a glance

Mega to ESP32, one line per event over UART:

```
EVT,<seq>,<event>,<valid>,<lat>,<lon>,<age_ms>,<tilt_deg>,<accel_g>,<since_ms>*<crc>
EVT,65537,CRASH_CONFIRMED,1,-6.248718,106.840957,842,0.00,7.214,7010*3D6E
```

ESP32 to dashboard, retained at QoS 1 on `resqpack/v1/devices/<device_id>/events`:

```json
{
  "device": "resqpack-esp32-01",
  "seq": 65537,
  "event": "CRASH_CONFIRMED",
  "valid": 1,
  "lat": -6.248718,
  "lon": 106.840957,
  "ts_ms": 1754236800000,
  "received_ms": 84213,
  "age_ms": 842,
  "accel_g": 7.214
}
```

Only `CRASH_CONFIRMED` and `MANUAL` are ever published; a cancelled alert transmits nothing, and
both boards enforce that independently. Full spec in [docs/PROTOCOL.md](docs/PROTOCOL.md).

## Limitations

- **The broker is public and unauthenticated.** Anyone who reads this repository can subscribe to
  the topic namespace or publish a forged alert into it. The gateway only accepts two event types
  and the dashboard renders every payload field as text rather than HTML, so a hostile device id
  cannot script-inject the page, but neither of those is confidentiality. A real deployment needs
  an authenticated broker with per-device credentials.
- **Detection is not validated.** The thresholds come from published measurements, and the tests use
  synthetic motion. Nobody has crashed in this vest. A rider who is hurt but upright and moving will not
  trigger it, and dropping the vest on the floor will. The full list is in
  [docs/DETECTION.md](docs/DETECTION.md#known-limits).
- **A power cut loses the crash.** Unsent events live in RAM, so a crash that also disconnects the
  battery is not reported.
- **Single alert channel.** The alert reaches a browser, and only a browser. No SMS, no phone call,
  no escalation if nobody is watching.

Next, in order: log real rides to check the thresholds; an authenticated broker with per-device
credentials; keep unsent crashes through a power cut; an escalation path that does not need an open tab.

## Credits

Built by [@benedictnareswara](https://github.com/benedictnareswara), with a firmware contribution
from [@michalts](https://github.com/michalts).

Inter and JetBrains Mono are bundled under the SIL Open Font License. Map tiles from
OpenStreetMap contributors. MQTT transport over the public HiveMQ broker.

## License

[MIT](LICENSE)
