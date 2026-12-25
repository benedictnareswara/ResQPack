# Architecture

How the three tiers are put together, and the invariants that keep them working. For the wire
formats themselves see [PROTOCOL.md](PROTOCOL.md), for the crash rule [DETECTION.md](DETECTION.md),
for pins [HARDWARE.md](HARDWARE.md).

```
MPU6050 + NEO-6M ──I²C / NMEA──▶ Mega 2560 ──UART CSV──▶ ESP32 ──MQTT/WiFi──▶ browser
   sensors                    firmware/mega/src      firmware/esp32/src   dashboard/src
```

## Mega firmware

`loop()` runs freely and nothing in it may wait, because a late sample is a missed impact. The
accelerometer is read every 5 ms. Modules are small `.hpp`/`.cpp` pairs with file-static state.

| Module | Responsibility |
|---|---|
| `app_config.hpp` | Every pin and timing |
| `detection_config.hpp` | Every crash threshold |
| `i2c_bitbang.cpp` | Open-drain I²C on pins 20/21 via direct AVR registers, including nine-pulse bus recovery. `Wire.h` was deliberately removed and should not come back: it can wait forever on a stuck bus. |
| `mpu6050.cpp` | Sets up the sensor, reads it, and notices when it has stopped telling the truth |
| `crash_detector.cpp` | The crash rule. Plain C++ with no Arduino dependency. |
| `safety_fsm.cpp` | Cancel window, alarm and confirmation. Takes the buzzer and the publisher as function pointers. |
| `gps_parser.cpp` | Parses `$GPRMC`/`$GNRMC` with a valid checksum, in integers, and keeps the latest fix |
| `button_input.cpp` | Debounced: one press, one `true` |
| `bridge_protocol.cpp` | Formats and parses the UART lines |
| `bridge_link.cpp` | Outbox, resends, acknowledgements, health messages, boot counter. The only writer to Serial2. |

### A sensor that lies

An MPU6050 that browns out wakes up asleep at ±2 g and still acknowledges every read, so a successful
read proves nothing. A reading only counts if it differs from the previous one, the settings are read
back every second, and an average far from 1 g for several seconds is treated as a broken axis.

On a fault the driver sets the sensor up again every second. Meanwhile the buzzer chirps every 3 s
and the dashboard shows that the crash sensor is not working. Repairing the sensor does not touch an
alert that is already running.

There is no watchdog. The stock Mega bootloader can leave it running and reset forever.

### Bench console

The `bench` build adds a serial console that can inject a crash or a button press, so the whole
alert path works on a bare board. The default `vest` build leaves it out, because an injected crash
cannot be told from a real one.

## ESP32 gateway

`bridge_line.cpp` checks and parses UART lines, `event_queue.cpp` holds events, `payload.cpp` builds
the JSON, and `main.cpp` connects them to WiFi, MQTT and NTP. The first three have no Arduino
dependency.

Events go into a ring buffer of 24 slots. The publisher only removes the head after the broker has
confirmed it, and only then acknowledges it to the Mega. When the buffer is full the oldest event
is dropped and `dropped` in the status payload goes up; the Mega still holds it and sends it again.

Connecting can block for about 20 seconds in the worst case: DNS, then TCP, then the broker. The
UART receive buffer is 8 kB so that nothing is lost meanwhile.

`ts_ms` is worked out when publishing, as the current time minus how long ago the trigger was. A crash
that waited ten minutes for a signal therefore still carries its real time.

**The gateway has no fallback position and must not grow one.** See
[PROTOCOL.md](PROTOCOL.md#who-owns-the-fallback-position).

The MQTT client ID is the device ID plus part of the chip's MAC address. Two boards flashed with the
example configuration would otherwise keep throwing each other off the public broker.

## Dashboard

| Directory | Holds |
|---|---|
| `src/lib` | Pure logic with unit tests: reading packets, telling a new crash from a copy, history |
| `src/hooks` | MQTT connection, siren, map, incident state |
| `src/components` | What is on screen |
| `src/app.jsx` | Connects them |

Styling is a hand-written token system in `src/index.css` (`--bg-*`, `--text-*`, `--space-*`,
`--radius-*`, `--shadow-*`). Extend those tokens rather than introducing a utility CSS framework.
Broker and topics come from `VITE_MQTT_BROKER`, `VITE_MQTT_TOPIC_PREFIX` and `VITE_MQTT_TOPIC_FILTER`,
each with a fallback in `lib/config.js`. The page fails over between brokers.

### Invariants that will break quietly if moved

**Never interpolate payload data into HTML.** Device IDs arrive from a public broker where anyone can
publish. Everything renders as JSX children or `textContent`. A `dangerouslySetInnerHTML`, or a
`bindPopup` given an HTML string, is an injection hole.

**One function decides whether a crash is new.** `classifyDelivery()` in `lib/delivery.js`. `seq` alone
is not enough: the first firmware restarted it at 0 on every power-up, so a number that had been seen
before could be a new crash. Clock evidence decides. When there is none, a live message alarms,
because a repeated alarm beats a missed one.

**Old replays do not alarm, recent ones do.** The broker replays the last event of each vest to every
dashboard that opens. An unseen one alarms if it happened in the last 10 minutes or while this page was
open. Anything older is listed without a sound.

**The siren loops until someone acknowledges, resolves or mutes.** Acknowledgement is stored, so a
reload in the middle of an alarm resumes it.

**Elapsed time reads the anchor, never the timestamp.** `alertAnchor()` pins it once per incident and
never in the future. A device with no synced clock would otherwise restart the count on every
redelivery.

**The alert sheet and bottom bar exist at every width**, hidden by CSS above 900 px, so crossing the
breakpoint mid-alert never remounts them. Below 900 px panels float *over* the map. Never
`display: none` the map or an ancestor, or Leaflet caches a 0×0 size and the tiles stay grey.
`--sheet-peek` must equal `MOBILE_SHEET_PEEK_PX`.

**Reduced motion parks animations on their final keyframe**, so `alert-breathe` is written with both
`0%` and `100%` at full strength. Simplifying it to `from`/`to` would make the alarm nearly invisible
for those users.

### Presentation overrides

`PRESENT_ALL_FIXES_AS_LOCKED` and `PRESENT_ALL_ALERTS_AS_CRASH` in `lib/presentation.js` both ship
`false`. They exist so a demo can be filmed indoors: the first shows a fallback position as a real GPS
fix, the second shows a button press as a crash. The stored data keeps the truth. Read these through
`showsGpsLock()`, `shownIncidentLabel()` and `shownIncidentBadge()`, never from the incident directly.

### Persistence

History is in `localStorage` under `resqpack:history:v1`, up to 100 entries, and preferences under
`resqpack:prefs:v1`. Unresolved incidents reopen after a reload. When a list is full, handled alerts
go first, then the oldest of whichever device has the most, so a flood of invented devices does not
easily push out a real crash.

## Tests

| Command | What runs |
|---|---|
| `make -C firmware/mega/test` | The real Mega firmware against a simulated accelerometer, GPS and ESP32 |
| `make -C firmware/esp32/test` | The real gateway against a simulated WiFi link and broker |
| `make -C firmware/link-test` | Both firmwares joined by a UART that loses and flips bytes, with ESP32 restarts |
| `npm test` in `dashboard/` | Packet and delivery logic, and the whole page with a fake broker and fake audio |

The firmware tests need only `make` and `g++`. None of them replaces a test on the vest.
