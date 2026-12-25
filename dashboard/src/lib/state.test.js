import { describe, expect, it } from "vitest";
import {
  DEVICE_LIMIT,
  DEVICE_STALE_MS,
  applyLiveEvent,
  applyStatus,
  deviceFault,
  markStaleDevices,
} from "./devices.js";
import { ledgerFromHistory } from "./delivery.js";
import {
  RESUME_ALARM_MS,
  acknowledge,
  addHistoryEntry,
  addIncident,
  alertAnchor,
  reopenIncidents,
} from "./incidents.js";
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

  it("keeps an unhandled crash through a flood from invented devices", () => {
    let open = addIncident([], incident(0));
    let history = [incident(0)];
    for (let id = 1; id < 500; id++) {
      const fake = incident(id, `fake-${id}`);
      open = addIncident(open, fake);
      history = addHistoryEntry(history, fake, 100);
    }
    expect(open).toHaveLength(200);
    expect(open[0].id).toBe(0);
    expect(history).toHaveLength(100);
    expect(history.at(-1).id).toBe(0);
  });

  it("gives up handled entries before unhandled ones", () => {
    let open = [];
    let history = [];
    for (let id = 0; id < 20; id++) {
      const entry = { ...incident(id), acknowledged: id === 5 };
      open = addIncident(open, entry);
      history = addHistoryEntry(history, entry, 20);
    }
    const kept = [...Array(21).keys()].filter((id) => id !== 5);
    expect(addIncident(open, incident(20)).map((i) => i.id)).toEqual(kept);
    const kept20 = addHistoryEntry(history, incident(20), 20).map((i) => i.id);
    expect(kept20).toEqual(kept.reverse());
  });

  it("acknowledges one or all", () => {
    const open = [incident(1), incident(2)];
    expect(acknowledge(open, 1).map((i) => i.acknowledged)).toEqual([true, false]);
    expect(acknowledge(open).map((i) => i.acknowledged)).toEqual([true, true]);
  });

  it("does not turn a legacy history entry into an acknowledged one", () => {
    expect(acknowledge([{ id: 1 }])).toEqual([{ id: 1 }]);
  });

  it("reopens what a reload interrupted", () => {
    const entry = (id, over) => ({
      id,
      key: `vest:${id}`,
      deviceId: "vest",
      status: "MANUAL",
      seenMs: T0,
      ...over,
    });
    const history = [
      { id: 6, status: "RESOLVED", deviceId: "vest", resolves: 4 },
      entry(5, { acknowledged: false }),
      entry(4, { acknowledged: true }),
      entry(3, { acknowledged: true }),
      entry(2, { acknowledged: false, seenMs: T0 - RESUME_ALARM_MS }),
      entry(1),
    ];
    const open = reopenIncidents(history, ledgerFromHistory(history), T0 + 1);
    expect(open.map((i) => [i.id, i.event, i.acknowledged])).toEqual([
      [2, "MANUAL", true],
      [3, "MANUAL", true],
      [5, "MANUAL", false],
    ]);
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
      { ...good, anchorMs: T0, tsMs: T0, seenMs: T0, receivedMs: null, accelG: null, ageMs: null },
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
