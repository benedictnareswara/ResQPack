// The list of open incidents, oldest first. Each crash is its own entry, so a second one from
// the same vest never replaces a first that nobody has handled.
const OPEN_LIMIT = 200;
const OPEN_LIMIT_PER_DEVICE = 20;

// How long an alert nobody acknowledged keeps alarming across page loads.
export const RESUME_ALARM_MS = 12 * 60 * 60 * 1000;

const isHandled = (entry) => entry.acknowledged !== false;

// Makes room in a full list, oldest first. Handled entries go before any that still need
// someone. After those, whoever holds the most gives up its oldest, and between equals the
// latest arrival yields: a flood of invented devices must not push out a crash that was
// already there.
const dropOne = (entries, candidates = entries) => {
  let dropped = candidates.find(isHandled);
  if (!dropped) {
    const held = new Map();
    candidates.forEach(({ deviceId }) => held.set(deviceId, (held.get(deviceId) ?? 0) + 1));
    const most = Math.max(...held.values());
    const [busiest] = [...held].findLast(([, count]) => count === most);
    dropped = candidates.find((entry) => entry.deviceId === busiest);
  }
  return entries.filter((entry) => entry !== dropped);
};

export const addIncident = (incidents, incident) => {
  if (incidents.some((open) => open.id === incident.id)) return incidents;
  const next = [...incidents, incident];
  // Bounds for a flood on the public broker. One noisy device uses up its own allowance first.
  const sameDevice = next.filter((open) => open.deviceId === incident.deviceId);
  if (sameDevice.length > OPEN_LIMIT_PER_DEVICE) return dropOne(next, sameDevice);
  return next.length > OPEN_LIMIT ? dropOne(next) : next;
};

// History is stored newest first.
export const addHistoryEntry = (history, entry, limit) => {
  const next = [entry, ...history];
  return next.length > limit ? dropOne(next.reverse()).reverse() : next;
};

// Works on open incidents and on history. With no id, acknowledges everything.
export const acknowledge = (entries, id = null) =>
  entries.map((entry) =>
    isHandled(entry) || (id !== null && entry.id !== id) ? entry : { ...entry, acknowledged: true },
  );

// The open list as a reload left it. Legacy entries stay in history: nothing says whether they
// were ever dealt with.
export const reopenIncidents = (history, ledger, nowMs) => {
  const openIds = new Set(
    ledger.filter((record) => !record.resolved && !record.legacy).map((record) => record.id),
  );
  return history
    .filter((entry) => openIds.has(entry.id))
    .reduceRight(
      (open, entry) =>
        addIncident(open, {
          ...entry,
          event: entry.status,
          acknowledged: entry.acknowledged || nowMs - entry.seenMs > RESUME_ALARM_MS,
        }),
      [],
    );
};

// The instant an alert's elapsed clock starts, decided once per event and then stored. An
// unsynced device has no trigger time, so its clock starts on arrival; a device clock slightly
// ahead of this one must not start it in the future.
export const alertAnchor = (incident, arrivalMs) =>
  incident.tsMs === null ? arrivalMs : Math.min(incident.tsMs, arrivalMs);
