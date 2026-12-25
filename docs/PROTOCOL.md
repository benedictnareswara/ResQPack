# Protocols

Two format boundaries hold the system together: text lines over UART between the Mega and the ESP32,
and JSON over MQTT between the ESP32 and the dashboard.

## UART: Mega ↔ ESP32

Serial2 on both boards, 115200 baud, one message per line, ended by `\n`.

```
EVT,<seq>,<event>,<valid>,<lat>,<lon>,<age_ms>,<tilt_deg>,<accel_g>,<since_ms>*<crc>     Mega → ESP32
HLT,<sensor_ok>,<gps_fix>*<crc>                                                          Mega → ESP32
ACK,<seq>*<crc>                                                                          ESP32 → Mega

EVT,65537,CRASH_CONFIRMED,1,-6.248718,106.840957,842,0.00,7.214,7010*3D6E
```

`<crc>` is CRC-16/CCITT-FALSE over everything before the `*`, as four uppercase hex digits. A line
without a valid one is dropped, and an event is then sent again. A garbled coordinate would send help
to the wrong place.

### Event fields

| Field | Meaning |
|---|---|
| `seq` | Upper 16 bits: how many times the Mega has booted, kept in EEPROM. Lower 16 bits: event number since boot, from 1. A number is therefore not reused after a restart. |
| `event` | `CRASH_CONFIRMED` or `MANUAL`. Nothing else is accepted. |
| `valid` | `1` if the GPS fix is fresh |
| `lat`, `lon` | Decimal degrees. When `valid` is 0, the last known fix, or `0,0` if there never was one. |
| `age_ms` | Age of the fix when the event was confirmed; `0` when invalid |
| `tilt_deg` | Always `0.00`, reserved |
| `accel_g` | For a crash, the largest peak of the impact, not the reading at the time of sending |
| `since_ms` | Time from the impact or button press to *this* transmission. It grows with every resend, which is how the ESP32 can work out when the crash happened. |

### Delivery

- The Mega keeps up to eight unacknowledged events. It sends each one every second for ten tries, then
  every ten seconds until it is acknowledged. When the outbox is full a button alert gives way before a
  crash.
- The ESP32 acknowledges only after the broker has confirmed the publish. If it restarts with events
  in memory, the Mega still has them and sends them again.
- A resend of an event that is still queued is ignored. A resend of one of the last 16 published
  events is acknowledged again without publishing.
- `HLT` goes out every 10 s, and at once when the crash sensor fails or recovers.

`firmware/protocol-vectors.txt` lists lines that must be accepted and rejected. Both firmware test
suites read it, so the two sides cannot drift apart unnoticed. Flash both boards from the same
version: the ESP32 ignores a Mega that sends no checksum, and the dashboard then reports the vest
controller as not responding.

## MQTT: ESP32 → dashboard

All messages are retained and sent at QoS 1.

### `resqpack/v1/devices/<device_id>/events`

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

- `ts_ms` is when the impact or button press happened, even if the event waited in a dead zone. It is
  **`0` until the clock has synced**, which means "unknown" and never 1970.
- `received_ms` is the ESP32's own uptime when the line arrived.

Retained means a dashboard opened later still receives the most recent incident of each vest.

### `resqpack/v1/devices/<device_id>/status`

```json
{ "device": "resqpack-esp32-01", "online": 1, "wifi": 1, "queue": 0, "dropped": 0, "uptime_ms": 84213,
  "mega": 1, "sensor": 1, "gps": 1 }
```

Published on connect, every 30 s, and at once when `mega`, `sensor` or `gps` changes. `mega` is 1 if
the Mega sent a valid line in the last 30 s. When it is 0, `sensor` and `gps` are 0 too and mean nothing.

The Last Will is `{"device":"<id>","online":0}`. It only fires after the broker's keepalive expires, so
consumers should also treat a device that has been silent for 90 s as offline.

## Who owns the fallback position

The **dashboard**, and nothing else. When `valid` is 0 it shows the alert at the location set under
Settings → Default location. The reported position stays in the payload.

Neither firmware may substitute one. Two owners of this decision will drift apart, and the wire should
keep saying what the GPS actually last saw.

## What reaches the network

Only `CRASH_CONFIRMED` and `MANUAL`. A cancelled alert transmits nothing. The states behind that:

- **Standby:** a detected crash or a button press sounds the alarm and opens the 5 s cancel window.
- **Pending:** a press cancels, and nothing is sent. When the window runs out the event is sent.
- **Confirmed:** the alarm stays on until a press silences it. That is local and sends nothing.

A crash outranks a button alert. If a tumbling rider presses the button, the crash takes the alert
over with a fresh window. After a crash alert is cleared, a further crash waits 3 s and is then raised.

How a crash is recognised is in [DETECTION.md](DETECTION.md).

## Serial test console (Mega)

Only in the bench build: `pio run -e bench -t upload`. Never wear it. Type into the serial monitor at
115200:

| Key | Effect |
|---|---|
| `c` | Inject a crash |
| `b` | Inject a button press |
| `s` | Print the alert state and the remaining countdown |

Injected events cannot be told apart downstream: they go through the same state machine and out to the
live broker. The console works with no MPU6050 attached.

## Changing a format

| Side | File |
|---|---|
| Mega writes and parses | `firmware/mega/src/bridge_protocol.cpp` |
| ESP32 parses, builds JSON | `firmware/esp32/src/bridge_line.cpp`, `payload.cpp` |
| Dashboard reads JSON | `dashboard/src/lib/packets.js`, `devices.js` |

Change all sides, the vectors and this page in one commit. Bump the topic version
(`resqpack/v1/...`) for anything an older dashboard could not read.
