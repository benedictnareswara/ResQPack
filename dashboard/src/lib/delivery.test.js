import { describe, expect, it } from "vitest";
import {
  BOOT_UNIQUE_REPEAT_MS,
  RECENT_TRIGGER_MS,
  classifyDelivery,
  incidentKey,
  ledgerFromHistory,
  recordDelivery,
} from "./delivery.js";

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
const kind = (ledger, incident, arrivalMs = T0, retained = false, loadedMs = arrivalMs) =>
  classifyDelivery(ledger, incident, { retained, arrivalMs, loadedMs }).kind;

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
    const { record } = classifyDelivery(ledger, crash(), {
      retained: true,
      arrivalMs: T0,
    });
    expect(record.id).toBe(1);
  });
});

describe("resends of a boot-unique seq", () => {
  const ledger = [known({ seq: BOOT_2 })];
  const resend = (over) => crash({ seq: BOOT_2, receivedMs: 8_000, ...over });

  it("matches for hours after the last copy, whatever the gateway clock did", () => {
    expect(kind(ledger, resend({ tsMs: T0 + 40_000 }), T0 + 60_000)).toBe("duplicate");
    expect(kind(ledger, resend({ tsMs: null }), T0 + 3 * HOUR)).toBe("duplicate");
    const unclocked = [known({ seq: BOOT_2, tsMs: null })];
    expect(kind(unclocked, resend({ tsMs: T0 - 900 }), T0 + 3 * HOUR)).toBe("duplicate");
  });

  it("counts the window from the last copy, not the first", () => {
    const seenMs = T0 + BOOT_UNIQUE_REPEAT_MS;
    const later = resend({ tsMs: null });
    expect(kind([known({ seq: BOOT_2, seenMs })], later, seenMs + HOUR)).toBe("duplicate");
    expect(kind(ledger, later, seenMs + HOUR)).toBe("new");
  });

  it("alarms when a replaced Mega reuses the seq for a later trigger", () => {
    expect(kind(ledger, resend({ tsMs: T0 + HOUR }), T0 + HOUR)).toBe("new");
  });
});

describe("replays of an unseen event", () => {
  const replay = (tsMs, arrivalMs, loadedMs) =>
    kind([], crash({ tsMs }), arrivalMs, true, loadedMs);

  it("alarms if it was triggered in the last ten minutes", () => {
    expect(replay(T0, T0 + RECENT_TRIGGER_MS)).toBe("new");
    expect(replay(T0, T0 + RECENT_TRIGGER_MS + 1)).toBe("retained");
  });

  it("alarms however late if it was triggered while the page was open", () => {
    expect(replay(T0, T0 + 4 * HOUR, T0 - 1)).toBe("new");
    expect(replay(T0, T0 + 4 * HOUR, T0 + 1)).toBe("retained");
  });

  it("stays silent without a trusted trigger time", () => {
    expect(replay(null, T0, T0 - HOUR)).toBe("retained");
  });

  it("is listed even if the vest has reported something newer or far in the future", () => {
    for (const ahead of [HOUR, 1000 * HOUR]) {
      const ledger = [known({ seq: 7, tsMs: T0 + ahead })];
      expect(kind(ledger, crash({ seq: 6 }), T0 + HOUR, true)).toBe("retained");
    }
  });

  it("is not taken for a resolved or legacy event without clock evidence", () => {
    const bare = { tsMs: null, receivedMs: null };
    for (const over of [{ resolved: true }, { legacy: true }]) {
      const ledger = [known({ ...bare, ...over })];
      expect(kind(ledger, crash(bare), T0 + HOUR, true)).toBe("retained");
      expect(kind(ledger, crash(bare), T0 + 10_000, true)).toBe("duplicate");
    }
  });
});

describe("other deliveries", () => {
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

  it("marks entries that never stored an acknowledgement as legacy", () => {
    const history = [entry(2, { acknowledged: false }), entry(1)];
    expect(ledgerFromHistory(history).map((r) => r.legacy)).toEqual([true, false]);
  });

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
