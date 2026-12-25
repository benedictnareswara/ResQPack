// Turns whatever arrives on the broker into incidents and device status. The broker is
// public, so every field is bounded here and nothing downstream has to check again.
import { DEFAULT_FALLBACK_LOCATION } from "./config.js";

export const MAX_PAYLOAD_BYTES = 4096;
const MAX_DEVICE_ID_LENGTH = 48;
const MAX_EVENT_LENGTH = 40;
const MAX_ACCEL_G = 1000;

// Mirrors MIN_VALID_EPOCH on the ESP32. Below this the device clock has not synced with NTP
// (the firmware publishes 0 until it does).
const MIN_VALID_EPOCH_MS = 1700000000000;
// A trigger time this far ahead is a wrong or forged clock, not network jitter.
const MAX_CLOCK_AHEAD_MS = 5 * 60 * 1000;

export const isValidLat = (value) => Number.isFinite(value) && Math.abs(value) <= 90;
export const isValidLng = (value) => Number.isFinite(value) && Math.abs(value) <= 180;

// Device IDs entered here become part of an MQTT topic. A '#', '+' or '/' would produce a
// wildcard or malformed topic, so the field accepts only what a firmware DEVICE_ID contains.
export const sanitizeDeviceId = (value) =>
  String(value || "")
    .replace(/[^A-Za-z0-9_-]/g, "")
    .slice(0, MAX_DEVICE_ID_LENGTH);

// Received IDs keep any printable character, minus control and text-direction characters that
// could make one ID look like another.
const cleanDeviceId = (value) =>
  String(value)
    .replace(/[\p{C}\u2028\u2029]/gu, "")
    .trim()
    .slice(0, MAX_DEVICE_ID_LENGTH);

const INCIDENT_EVENTS = new Set([
  "ACCIDENT",
  "ACCIDENT_DETECTED",
  "ALERT",
  "COLLISION",
  "CRASH",
  "CRASH_CONFIRMED",
  "CRASH_DETECTED",
  "CRASHED",
  "EMERGENCY",
  "IMPACT",
  "IMPACT_DETECTED",
  "MANUAL",
  "SOS",
]);
const INCIDENT_WORDS = new Set([
  "CRASH",
  "CRASHED",
  "ACCIDENT",
  "COLLISION",
  "IMPACT",
  "EMERGENCY",
  "SOS",
]);
const CLEAR_EVENTS = new Set(["CLEAR", "NO_CRASH", "NORMAL", "OK", "ONLINE", "RESOLVED", "SAFE"]);

const isScalar = (value) =>
  (typeof value === "string" && value !== "") || Number.isFinite(value) || value === true;
const firstScalar = (...values) => values.find(isScalar);

const firstNumber = (...values) => {
  const value = firstScalar(...values);
  if (value === undefined || value === true) return null;
  const parsed = Number(value);
  return Number.isFinite(parsed) ? parsed : null;
};

const inRange = (value, min, max) =>
  value !== null && value >= min && value <= max ? value : null;
const count = (value) => inRange(value, 0, Number.MAX_SAFE_INTEGER);

const isTruthyFlag = (value) =>
  value === true ||
  value === 1 ||
  (typeof value === "string" &&
    ["1", "TRUE", "YES", "Y", "CRASH", "CRASHED", "DETECTED"].includes(value.trim().toUpperCase()));

// Three states: older firmware does not send the field, and "not reported" must stay
// distinguishable from "not working".
const optionalFlag = (value) => {
  if (isTruthyFlag(value)) return true;
  return value === 0 || value === false || value === "0" ? false : null;
};

const parseObject = (raw) => {
  const asObject = (data) => (data && typeof data === "object" ? data : null);
  try {
    return asObject(JSON.parse(raw));
  } catch {
    // The gateway's printf writes a missing coordinate as a bare nan, which JSON forbids. The
    // alert around it is still real.
    try {
      return asObject(
        JSON.parse(raw.replace(/:\s*[-+]?(?:nan|inf(?:inity)?)\s*(?=[,}])/gi, ":null")),
      );
    } catch {
      return null;
    }
  }
};

const deviceIdFromTopic = (topic) => topic.split("/")[3];

// Epoch ms of the trigger, or null when the device clock cannot be trusted.
const parseTriggerTime = (value, nowMs) => {
  let ms = null;
  if (typeof value === "number") ms = value < 1e12 ? value * 1000 : value;
  else if (typeof value === "string") ms = Date.parse(value);
  return inRange(ms, MIN_VALID_EPOCH_MS, nowMs + MAX_CLOCK_AHEAD_MS);
};

const normalizeEventText = (value) =>
  value === undefined
    ? ""
    : String(value)
        .slice(0, MAX_EVENT_LENGTH)
        .trim()
        .toUpperCase()
        .replace(/[^A-Z0-9]+/g, "_")
        .replace(/^_+|_+$/g, "");

const isIncidentEvent = (data, eventText) => {
  if (CLEAR_EVENTS.has(eventText) || /^(NO|NOT)_CRASH/.test(eventText)) return false;
  return (
    INCIDENT_EVENTS.has(eventText) ||
    eventText.split("_").some((word) => INCIDENT_WORDS.has(word)) ||
    [
      data.crash,
      data.isCrash,
      data.crashDetected,
      data.crash_detected,
      data.accident,
      data.impactDetected,
      data.impact_detected,
    ].some(isTruthyFlag)
  );
};

// Returns null for anything that is not an incident.
export const normalizeCrashPacket = (
  raw,
  topic = "",
  fallback = DEFAULT_FALLBACK_LOCATION,
  nowMs = Date.now(),
) => {
  const data = parseObject(raw);
  if (!data) return null;
  const eventText = normalizeEventText(firstScalar(data.event, data.status, data.type, data.code));
  if (!isIncidentEvent(data, eventText)) return null;

  const lat = firstNumber(data.lat, data.latitude, data.gps?.lat, data.location?.lat);
  const lng = firstNumber(
    data.lng,
    data.lon,
    data.longitude,
    data.gps?.lng,
    data.gps?.lon,
    data.location?.lng,
    data.location?.lon,
  );
  // A fix means the sensor's coordinates, no fix means the configured default. The override
  // applies whenever `valid` is not set, so a stale last-known position is replaced too; the
  // raw payload keeps it. A position that is off the globe is no fix, whatever `valid` says.
  const gpsValid = isTruthyFlag(data.valid) && isValidLat(lat) && isValidLng(lng);

  const tsMs = parseTriggerTime(firstScalar(data.ts_ms, data.timestamp, data.time, data.ts), nowMs);
  const deviceId = firstScalar(
    data.deviceId,
    data.device_id,
    data.device,
    data.id,
    data.clientId,
    deviceIdFromTopic(topic),
  );

  return {
    deviceId: cleanDeviceId(deviceId ?? "") || "ESP32-UNKNOWN",
    seq: count(firstNumber(data.seq)),
    lat: gpsValid ? lat : fallback.lat,
    lng: gpsValid ? lng : fallback.lng,
    // When false, lat/lng are the configured fallback rather than a measurement.
    gpsValid,
    tsMs,
    clockSynced: tsMs !== null,
    receivedMs: count(firstNumber(data.received_ms)),
    accelG: inRange(firstNumber(data.accel_g, data.accelG), 0, MAX_ACCEL_G),
    ageMs: count(firstNumber(data.age_ms, data.ageMs)),
    event: eventText || "CRASH_CONFIRMED",
    raw: data,
  };
};

export const normalizeStatusPacket = (raw, topic = "") => {
  const data = parseObject(raw);
  if (!data) return null;
  const deviceId = cleanDeviceId(
    firstScalar(data.device, data.deviceId, data.device_id, deviceIdFromTopic(topic)) ?? "",
  );
  if (!deviceId) return null;

  return {
    deviceId,
    online: isTruthyFlag(data.online),
    dropped: count(firstNumber(data.dropped)),
    mega: optionalFlag(data.mega),
    sensor: optionalFlag(data.sensor),
    gps: optionalFlag(data.gps),
  };
};
