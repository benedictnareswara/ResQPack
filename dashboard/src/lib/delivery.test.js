import { describe, expect, it } from "vitest";
import { classifyDelivery, incidentKey, ledgerFromHistory, recordDelivery } from "./delivery.js";

const T0 = 1_790_000_000_000;
const HOUR = 3_600_000;
const BOOT_2 = (2 << 16) | 1;

const crash = (over = {}) => ({
  deviceId: "vest",
  seq: 0,
  event: "CRASH_CONFIRMED",
  tsMs: T0,
  receivedMs: 60_000,
  ...over,
});
const known = (over = {}) => {
  const incident = crash(over);
  return {
    ...incident,
    id: 1,
    key: incidentKey(incident),
    seenMs: T0,
    anchorMs: T0,
    resolved: false,
    ...over,
  };
};
const kind = (ledger, incident, arrivalMs = T0, retained = false) =>
  classifyDelivery(ledger, incident, { retained, arrivalMs }).kind;

describe("seq reused after a vest reboot (older firmware)", () => {
  it("alarms when the same seq carries a later trigger time", () => {
    const next = crash({ tsMs: T0 + HOUR, receivedMs: 45_000 });
    expect(kind([known()], next, T0 + HOUR)).toBe("new");
  });

  it("alarms against history saved before received_ms was stored", () => {
    const next = crash({ tsMs: T0 + HOUR });
    expect(kind([known({ receivedMs: null })], next, T0 + HOUR)).toBe("new");
  });

  it("alarms with an unsynced clock when received_ms differs", () => {
    const next = crash({ tsMs: null, receivedMs: 9_000 });
    expect(kind([known({ tsMs: null })], next, T0 + 5_000)).toBe("new");
  });

  it("alarms with no clock evidence at all once the redelivery window has passed", () => {
    const ledger = [known({ tsMs: null, receivedMs: null })];
    expect(kind(ledger, crash({ tsMs: null }), T0 + HOUR)).toBe("new");
    expect(kind(ledger, crash({ tsMs: null }), T0 + 10_000)).toBe("duplicate");
  });

  it("alarms on a second power cycle within seconds of the first crash", () => {
    const next = crash({ tsMs: T0 + 20_000, receivedMs: 7_000 });
    expect(kind([known()], next, T0 + 20_000)).toBe("new");
  });
});

describe("redelivery", () => {
  it("recognises an exact copy", () => {
    expect(kind([known()], crash())).toBe("duplicate");
  });

  it("recognises a publish retry that older firmware stamped with a later time", () => {
    expect(kind([known()], crash({ tsMs: T0 + 10 * 60_000 }), T0 + 10 * 60_000)).toBe("duplicate");
  });

  it("recognises a resend through a rebooted gateway when seq is boot-unique", () => {
    const ledger = [known({ seq: BOOT_2 })];
    const resend = crash({ seq: BOOT_2, receivedMs: 8_000, tsMs: T0 + 900 });
    expect(kind(ledger, resend, T0 + 40_000)).toBe("duplicate");
    expect(kind(ledger, { ...resend, tsMs: null }, T0 + 40_000)).toBe("duplicate");
  });

  it("matches a replay whose clock evidence is missing to the stored event", () => {
    const ledger = [known({ tsMs: null, receivedMs: null })];
    expect(kind(ledger, crash({ tsMs: null }), T0 + HOUR, true)).toBe("duplicate");
  });

  it("finds the right record when one seq was used in several boots", () => {
    const ledger = [known({ id: 1 }), known({ id: 2, tsMs: T0 + HOUR, receivedMs: 5 })];
    const { record } = classifyDelivery(ledger, crash(), { retained: true, arrivalMs: T0 });
    expect(record.id).toBe(1);
  });
});

describe("other deliveries", () => {
  it("lists an unseen retained event without calling it new", () => {
    expect(kind([], crash(), T0, true)).toBe("retained");
    expect(kind([known()], crash({ tsMs: T0 + HOUR, receivedMs: 5 }), T0, true)).toBe("retained");
  });

  it("calls a replay older than the device's latest event stale", () => {
    const ledger = [known({ seq: 7, tsMs: T0 + HOUR })];
    expect(kind(ledger, crash({ seq: 6 }), T0 + HOUR, true)).toBe("stale");
    expect(kind(ledger, crash({ deviceId: "other" }), T0 + HOUR, true)).toBe("retained");
  });

  it("still alarms for a live event that was queued behind a newer one", () => {
    const ledger = [known({ seq: 7, tsMs: T0 + HOUR })];
    expect(kind(ledger, crash({ seq: 6 }), T0 + HOUR)).toBe("new");
  });

  it("keeps recent events after hundreds of others", () => {
    const ledger = [];
    for (let seq = 0; seq < 1500; seq++) recordDelivery(ledger, known({ seq }));
    expect(ledger).toHaveLength(1000);
    expect(kind(ledger, crash({ seq: 700 }))).toBe("duplicate");
  });
});

describe("ledgerFromHistory", () => {
  const entry = (id, over = {}) => ({ ...known({ id }), status: "CRASH_CONFIRMED", ...over });

  it("marks only the incident a RESOLVED entry names", () => {
    const history = [
      { id: 3, status: "RESOLVED", deviceId: "vest", resolves: 1 },
      entry(2),
      entry(1),
    ];
    expect(ledgerFromHistory(history).map((r) => [r.id, r.resolved])).toEqual([
      [1, true],
      [2, false],
    ]);
  });

  it("applies an older RESOLVED entry to that device's earlier events only", () => {
    const history = [entry(4), { id: 3, status: "RESOLVED", deviceId: "vest" }, entry(1)];
    expect(ledgerFromHistory(history).map((r) => [r.id, r.resolved])).toEqual([
      [1, true],
      [4, false],
    ]);
  });
});
