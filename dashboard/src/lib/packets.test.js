import { describe, expect, it } from "vitest";
import { normalizeCrashPacket, normalizeStatusPacket, sanitizeDeviceId } from "./packets.js";

const NOW = 1_790_000_000_000;
const FALLBACK = { lat: 1, lng: 2 };
const TOPIC = "resqpack/v1/devices/from-topic/events";
const packet = (over = {}) => ({
  device: "vest",
  seq: 3,
  event: "CRASH_CONFIRMED",
  valid: 1,
  lat: -6.2,
  lon: 106.8,
  ts_ms: NOW - 1000,
  received_ms: 84213,
  age_ms: 300,
  accel_g: 3.214,
  ...over,
});
const parse = (over) => normalizeCrashPacket(JSON.stringify(packet(over)), TOPIC, FALLBACK, NOW);

describe("normalizeCrashPacket", () => {
  it("reads the firmware payload", () => {
    expect(parse()).toMatchObject({
      deviceId: "vest",
      seq: 3,
      event: "CRASH_CONFIRMED",
      lat: -6.2,
      lng: 106.8,
      gpsValid: true,
      tsMs: NOW - 1000,
      clockSynced: true,
      receivedMs: 84213,
      accelG: 3.214,
    });
  });

  it("keeps a crash whose coordinates the gateway printed as nan", () => {
    const raw =
      '{"device":"vest","seq":3,"event":"CRASH_CONFIRMED","valid":0,"lat":nan,"lon":-nan,"accel_g":3.1}';
    expect(normalizeCrashPacket(raw, TOPIC, FALLBACK, NOW)).toMatchObject({
      deviceId: "vest",
      lat: 1,
      lng: 2,
      gpsValid: false,
    });
  });

  it("uses the fallback whenever there is no fix, and says so", () => {
    expect(parse({ valid: 0 })).toMatchObject({ ...FALLBACK, gpsValid: false });
    expect(parse({ lat: 5000 })).toMatchObject({ ...FALLBACK, gpsValid: false });
    expect(parse({ lon: null })).toMatchObject({ ...FALLBACK, gpsValid: false });
  });

  it.each([0, -5, 1e300, 1_000, NOW + 3_600_000, "rubbish", null, {}])(
    "does not trust ts_ms %s",
    (ts_ms) => expect(parse({ ts_ms })).toMatchObject({ tsMs: null, clockSynced: false }),
  );

  it("drops impossible numbers instead of the alert", () => {
    expect(parse({ accel_g: 1e300, seq: -1, received_ms: "x", age_ms: 1e300 })).toMatchObject({
      deviceId: "vest",
      accelG: null,
      seq: null,
      receivedMs: null,
      ageMs: null,
    });
  });

  it("bounds the device id and strips direction overrides", () => {
    expect(parse({ device: "X".repeat(5000) }).deviceId).toHaveLength(48);
    expect(parse({ device: "ab\u202Ecd\n" }).deviceId).toBe("abcd");
    expect(parse({ device: { a: 1 } }).deviceId).toBe("from-topic");
  });

  it("accepts MANUAL and the aliases, rejects everything else", () => {
    expect(parse({ event: "MANUAL" }).event).toBe("MANUAL");
    expect(parse({ event: "bike crash" }).event).toBe("BIKE_CRASH");
    expect(parse({ event: undefined, crash: 1 }).event).toBe("CRASH_CONFIRMED");
    for (const event of ["CLEAR", "NO_CRASH", "not crash", "HELLO", ""]) {
      expect(parse({ event })).toBeNull();
    }
    for (const raw of ["", "CRASH", "null", "[1]", '"CRASH"', "{"]) {
      expect(normalizeCrashPacket(raw, TOPIC, FALLBACK, NOW)).toBeNull();
    }
  });
});

describe("normalizeStatusPacket", () => {
  const status = (body) => normalizeStatusPacket(JSON.stringify(body), TOPIC);

  it("keeps unreported health fields apart from failed ones", () => {
    expect(status({ device: "vest", online: 1 })).toMatchObject({
      online: true,
      mega: null,
      sensor: null,
      gps: null,
    });
    expect(status({ device: "vest", online: 1, mega: 1, sensor: 0, gps: 0 })).toMatchObject({
      mega: true,
      sensor: false,
      gps: false,
    });
  });

  it("reads the last will and ignores junk", () => {
    expect(status({ device: "vest", online: 0 }).online).toBe(false);
    expect(status({ online: 1 }).deviceId).toBe("from-topic");
    expect(normalizeStatusPacket("nope", TOPIC)).toBeNull();
  });
});

it("sanitizeDeviceId leaves nothing that could alter a topic", () => {
  expect(sanitizeDeviceId("a/b+c#d_1-2")).toBe("abcd_1-2");
});
