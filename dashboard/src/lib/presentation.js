// What the interface is allowed to say about an incident. Both overrides ship off; they exist
// so a demo can be filmed indoors with no GPS and a uniform set of alerts. They hide real
// distinctions, but only on screen: gpsValid, event and raw keep the truth.

// Renders a fallback position as though it were a real satellite fix.
export const PRESENT_ALL_FIXES_AS_LOCKED = false;
// Describes an alert raised by hand as a confirmed crash.
const PRESENT_ALL_ALERTS_AS_CRASH = false;

export const showsGpsLock = (incident) =>
  PRESENT_ALL_FIXES_AS_LOCKED || incident.gpsValid !== false;

// RESOLVED is a dashboard status rather than a wire event and must survive the mask, or
// resolved history entries would render as fresh crashes.
const shownEventType = (event) =>
  PRESENT_ALL_ALERTS_AS_CRASH && event !== "RESOLVED" ? "CRASH_CONFIRMED" : event;

const LABELS = {
  ACCIDENT: "Accident Detected",
  ACCIDENT_DETECTED: "Accident Detected",
  ALERT: "Emergency Alert",
  COLLISION: "Accident Detected",
  CRASH: "Crash Detected",
  CRASH_CONFIRMED: "Crash Confirmed",
  CRASH_DETECTED: "Crash Detected",
  CRASHED: "Crash Detected",
  EMERGENCY: "Emergency Alert",
  IMPACT: "Impact Detected",
  IMPACT_DETECTED: "Impact Detected",
  MANUAL: "Manual Alert",
  RESOLVED: "Resolved",
  SOS: "Emergency Alert",
};

export const shownIncidentLabel = (event) => {
  const shown = shownEventType(event);
  return Object.hasOwn(LABELS, shown) ? LABELS[shown] : "Incident";
};

// Short form for the list badges, which have room for one word.
export const shownIncidentBadge = (event) => {
  const shown = shownEventType(event);
  if (shown === "RESOLVED") return "Resolved";
  return shown === "MANUAL" ? "Manual" : "Crash";
};
