// Decides whether a delivery is a crash nobody has seen or another copy of a known one.
// Getting this wrong in one direction swallows a real crash, in the other it re-alarms, so
// the rule lives in one pure function.

// Two deliveries of one trigger can differ slightly in ts_ms, because the gateway derives it
// from a relative age on every send.
export const SAME_TRIGGER_MS = 30 * 1000;

// How long a repeated seq counts as a redelivery when neither side has a usable clock.
export const UNCLOCKED_REPEAT_MS = 2 * 60 * 1000;

// The Mega resends an unacknowledged line for as long as it is powered, so a boot-unique seq
// stays a redelivery for this long after its last copy. It does expire, because a replaced
// Mega counts its boots from the start again.
export const BOOT_UNIQUE_REPEAT_MS = 6 * 60 * 60 * 1000;

// A replay of an unseen crash alarms if it was triggered this recently. Older ones alarm only
// if they happened while this page was open, so opening a dashboard later stays quiet.
export const RECENT_TRIGGER_MS = 10 * 60 * 1000;

// Newer Mega firmware puts a boot counter in the upper 16 bits of seq. Anything below this
// comes from firmware that restarts at 0 on every power-up, where a repeated seq means little.
export const FIRST_BOOT_UNIQUE_SEQ = 0x10000;

const LEDGER_LIMIT = 1000;

export const incidentKey = ({ deviceId, seq, tsMs, event }) =>
  `${deviceId}:${seq ?? `${tsMs ?? "?"}:${event}`}`;

const isSameEvent = (record, incident, { retained, arrivalMs }) => {
  // received_ms is stamped once, when the gateway reads the line from the Mega. A publish
  // retry repeats it even though older firmware re-stamps ts_ms each time.
  if (record.receivedMs !== null && incident.receivedMs !== null) {
    if (record.receivedMs === incident.receivedMs) return true;
    // Older firmware sends each line once, so a second arrival is a second event. Newer
    // firmware does resend lines, but its seq is unique across boots.
    if (!(incident.seq >= FIRST_BOOT_UNIQUE_SEQ)) return false;
  }
  const sinceSeenMs = arrivalMs - record.seenMs;
  const bothClocked = record.tsMs !== null && incident.tsMs !== null;
  if (bothClocked && Math.abs(incident.tsMs - record.tsMs) <= SAME_TRIGGER_MS) return true;
  if (incident.seq >= FIRST_BOOT_UNIQUE_SEQ) {
    // Nothing triggered after the last copy arrived can be a resend of it.
    const triggeredSince =
      incident.tsMs !== null && incident.tsMs - record.seenMs > UNCLOCKED_REPEAT_MS;
    return !triggeredSince && sinceSeenMs <= BOOT_UNIQUE_REPEAT_MS;
  }
  if (bothClocked) return false;
  // No evidence either way. A live message long after the stored event is treated as a new
  // crash, because a repeated alarm beats a missed one. A replay is most likely the stored
  // event, but it is only matched to one that is on screen, or a new crash could stay hidden.
  if (sinceSeenMs <= UNCLOCKED_REPEAT_MS) return true;
  return retained && !record.resolved && !record.legacy;
};

// kind:
//   new       unseen, and live or recent enough: must alarm
//   duplicate another copy of `record`
//   retained  unseen, but an old event replayed by the broker: list it without alarming
export const classifyDelivery = (ledger, incident, { retained, arrivalMs, loadedMs }) => {
  const key = incidentKey(incident);
  const record = ledger.findLast(
    (known) => known.key === key && isSameEvent(known, incident, { retained, arrivalMs }),
  );
  if (record) return { kind: "duplicate", record };

  const isRecent =
    incident.tsMs !== null &&
    (incident.tsMs > loadedMs || arrivalMs - incident.tsMs <= RECENT_TRIGGER_MS);
  return { kind: !retained || isRecent ? "new" : "retained", record: null };
};

export const recordDelivery = (ledger, record) => {
  ledger.push(record);
  if (ledger.length > LEDGER_LIMIT) ledger.shift();
};

// Rebuilds the ledger after a reload. History is stored newest first.
export const ledgerFromHistory = (history) => {
  const ledger = [];
  [...history].reverse().forEach((entry) => {
    if (entry.status === "RESOLVED") {
      ledger.forEach((record) => {
        // Entries written before `resolves` existed closed the device's only open incident.
        const closed = Number.isFinite(entry.resolves)
          ? record.id === entry.resolves
          : record.deviceId === entry.deviceId;
        if (closed) record.resolved = true;
      });
      return;
    }
    if (!entry.key) return;
    ledger.push({
      id: entry.id,
      key: entry.key,
      deviceId: entry.deviceId,
      tsMs: entry.tsMs,
      receivedMs: entry.receivedMs,
      seenMs: entry.seenMs,
      anchorMs: entry.anchorMs,
      resolved: false,
      // Written by a dashboard that did not store whether anyone had seen the alert.
      legacy: typeof entry.acknowledged !== "boolean",
    });
  });
  return ledger;
};
