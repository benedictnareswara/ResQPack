import { describe, expect, it } from "vitest";
import {
  DEVICE_LIMIT,
  DEVICE_STALE_MS,
  applyLiveEvent,
  applyStatus,
  deviceFault,
  markStaleDevices,
} from "./devices.js";
import { acknowledge, addIncident, alertAnchor } from "./incidents.js";
import { parseHistory } from "./storage.js";
import { formatElapsed } from "./format.js";

const T0 = 1_790_000_000_000;
const status = (over = {}) => ({
  deviceId: "vest",
  online: true,
  dropped: 0,
  mega: null,
  sensor: null,
  gps: null,
  ...over,
});

describe("devices", () => {
  it("does not count a replayed status as a sighting", () => {
    const devices = applyStatus({}, status(), { retained: true, nowMs: T0 });
    expect(devices.vest).toMatchObject({ online: true, lastSeen: null });
    expect(markStaleDevices(devices, T0 + DEVICE_STALE_MS + 1).vest.online).toBe(false);
  });

  it("keeps the last sighting when the last will arrives", () => {
    let devices = applyStatus({}, status(), { retained: false, nowMs: T0 });
    devices = applyStatus(devices, status({ online: false }), { retained: false, nowMs: T0 + 9 });
    expect(devices.vest).toMatchObject({ online: false, lastSeen: T0 });
    expect(applyLiveEvent(devices, "vest", T0 + 20).vest).toMatchObject({
      online: true,
      lastSeen: T0 + 20,
    });
  });

  it("bounds the roster and evicts the quietest device", () => {
    let devices = {};
    for (let i = 0; i <= DEVICE_LIMIT; i++) devices = applyLiveEvent(devices, `d${i}`, T0 + i);
    expect(Object.keys(devices)).toHaveLength(DEVICE_LIMIT);
    expect(devices.d0).toBeUndefined();
  });

  it("survives device ids that name object internals", () => {
    const devices = applyLiveEvent(applyLiveEvent({}, "__proto__", T0), "constructor", T0);
    expect(Object.keys(devices).sort()).toEqual(["__proto__", "constructor"]);
  });

  it("reports a fault only for what the firmware says is broken", () => {
    expect(deviceFault(status())).toBeNull();
    expect(deviceFault(status({ mega: true, sensor: true, gps: false }))).toBeNull();
    expect(deviceFault(status({ mega: true, sensor: false })).title).toMatch(/sensor/);
    expect(deviceFault(status({ mega: false, sensor: false })).title).toMatch(/controller/);
    expect(deviceFault(status({ online: false, sensor: false }))).toBeNull();
  });
});

describe("open incidents", () => {
  const incident = (id, deviceId = "vest") => ({ id, deviceId, acknowledged: false });

  it("keeps two crashes from one vest apart and ignores a repeat", () => {
    const open = addIncident(addIncident([], incident(1)), incident(2));
    expect(open.map((i) => i.id)).toEqual([1, 2]);
    expect(addIncident(open, incident(2))).toBe(open);
  });

  it("does not let one noisy device push out another's incident", () => {
    let open = addIncident([], incident(0, "vest"));
    for (let id = 1; id < 500; id++) open = addIncident(open, incident(id, "noise"));
    expect(open).toHaveLength(21);
    expect(open[0].deviceId).toBe("vest");
  });

  it("acknowledges one or all", () => {
    const open = [incident(1), incident(2)];
    expect(acknowledge(open, 1).map((i) => i.acknowledged)).toEqual([true, false]);
    expect(acknowledge(open).map((i) => i.acknowledged)).toEqual([true, true]);
  });

  it("anchors the clock to the trigger, never to the future", () => {
    expect(alertAnchor({ tsMs: T0 - 600_000 }, T0)).toBe(T0 - 600_000);
    expect(alertAnchor({ tsMs: T0 + 5_000 }, T0)).toBe(T0);
    expect(alertAnchor({ tsMs: null }, T0)).toBe(T0);
  });
});

describe("parseHistory", () => {
  const good = {
    id: 4,
    key: "vest:0",
    deviceId: "vest",
    lat: -6.2,
    lng: 106.8,
    timestamp: new Date(T0).toISOString(),
    clockSynced: true,
    status: "CRASH_CONFIRMED",
  };

  it("drops damaged entries and keeps the rest", () => {
    const stored = [null, 5, { id: 1 }, { ...good, lat: "a" }, { ...good, timestamp: "zz" }, good];
    expect(parseHistory(JSON.stringify(stored))).toEqual([
      { ...good, anchorMs: T0, tsMs: T0, seenMs: T0, receivedMs: null, accelG: null },
    ]);
    for (const json of [null, "", "{", "{}", "null"]) expect(parseHistory(json)).toEqual([]);
  });

  it("gives duplicate ids a new one", () => {
    expect(parseHistory(JSON.stringify([good, good])).map((e) => e.id)).toEqual([4, 5]);
  });
});

it("formatElapsed", () => {
  expect([4_000, 252_000, 3_753_000, 100 * 3_600_000].map(formatElapsed)).toEqual([
    "0:04",
    "4:12",
    "1:02:33",
    "4d 4h",
  ]);
});
