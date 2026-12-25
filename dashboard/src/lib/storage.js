import { isValidLat, isValidLng } from "./packets.js";

const HISTORY_STORAGE_KEY = "resqpack:history:v1";
const PREFS_STORAGE_KEY = "resqpack:prefs:v1";
const THEME_STORAGE_KEY = "theme";
export const HISTORY_LIMIT = 100;

// Storage can be missing, full or blocked by the browser. The dashboard then keeps its state
// for this session only.
const read = (key) => {
  try {
    return localStorage.getItem(key);
  } catch {
    return null;
  }
};
const write = (key, value) => {
  try {
    localStorage.setItem(key, value);
  } catch {
    /* see above */
  }
};

const finiteOrNull = (value) => (Number.isFinite(value) ? value : null);

// One damaged entry must not cost the rest of the history or crash the page when it renders.
export const parseHistory = (json) => {
  let stored;
  try {
    stored = JSON.parse(json);
  } catch {
    return [];
  }
  if (!Array.isArray(stored)) return [];

  const entries = stored
    .slice(0, HISTORY_LIMIT)
    .filter(
      (entry) =>
        entry &&
        typeof entry.deviceId === "string" &&
        typeof entry.status === "string" &&
        isValidLat(entry.lat) &&
        isValidLng(entry.lng) &&
        Number.isFinite(Date.parse(entry.timestamp)),
    );
  const usedIds = new Set();
  let nextId = entries.reduce(
    (max, { id }) => (Number.isSafeInteger(id) ? Math.max(max, id) : max),
    0,
  );

  return entries.map((entry) => {
    const id = Number.isSafeInteger(entry.id) && !usedIds.has(entry.id) ? entry.id : ++nextId;
    usedIds.add(id);
    // Older entries have no anchor or identity fields; their timestamp stands in.
    const timestampMs = Date.parse(entry.timestamp);
    const anchorMs = finiteOrNull(entry.anchorMs) ?? timestampMs;
    return {
      ...entry,
      id,
      key: typeof entry.key === "string" ? entry.key : null,
      anchorMs,
      tsMs: finiteOrNull(entry.tsMs) ?? (entry.clockSynced === false ? null : timestampMs),
      receivedMs: finiteOrNull(entry.receivedMs),
      seenMs: finiteOrNull(entry.seenMs) ?? anchorMs,
      accelG: finiteOrNull(entry.accelG),
      ageMs: finiteOrNull(entry.ageMs),
    };
  });
};

export const loadHistory = () => parseHistory(read(HISTORY_STORAGE_KEY));
export const saveHistory = (history) => write(HISTORY_STORAGE_KEY, JSON.stringify(history));

export const loadPrefs = () => {
  try {
    const prefs = JSON.parse(read(PREFS_STORAGE_KEY));
    return prefs && typeof prefs === "object" ? prefs : {};
  } catch {
    return {};
  }
};
export const savePrefs = (prefs) => write(PREFS_STORAGE_KEY, JSON.stringify(prefs));

export const loadTheme = () => {
  const stored = read(THEME_STORAGE_KEY);
  if (stored === "dark" || stored === "light") return stored;
  return window.matchMedia?.("(prefers-color-scheme: light)").matches ? "light" : "dark";
};
export const saveTheme = (theme) => write(THEME_STORAGE_KEY, theme);
