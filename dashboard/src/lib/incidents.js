// The list of open incidents, oldest first. Each crash is its own entry, so a second one from
// the same vest never replaces a first that nobody has handled.
const OPEN_LIMIT = 200;
const OPEN_LIMIT_PER_DEVICE = 20;

const dropOldest = (incidents, matches) => {
  const index = incidents.findIndex(matches);
  return incidents.filter((_, i) => i !== index);
};

export const addIncident = (incidents, incident) => {
  if (incidents.some((open) => open.id === incident.id)) return incidents;
  const next = [...incidents, incident];
  const isSameDevice = (open) => open.deviceId === incident.deviceId;
  // Bounds for a flood on the public broker. One noisy device uses up its own allowance first.
  if (next.filter(isSameDevice).length > OPEN_LIMIT_PER_DEVICE)
    return dropOldest(next, isSameDevice);
  return next.length > OPEN_LIMIT ? dropOldest(next, () => true) : next;
};

// With no id, acknowledges everything.
export const acknowledge = (incidents, id = null) =>
  incidents.map((open) =>
    open.acknowledged || (id !== null && open.id !== id) ? open : { ...open, acknowledged: true },
  );

// The instant an alert's elapsed clock starts, decided once per event and then stored. An
// unsynced device has no trigger time, so its clock starts on arrival; a device clock slightly
// ahead of this one must not start it in the future.
export const alertAnchor = (incident, arrivalMs) =>
  incident.tsMs === null ? arrivalMs : Math.min(incident.tsMs, arrivalMs);
