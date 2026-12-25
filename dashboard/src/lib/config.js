// Where the map sits before any incident arrives: central Jakarta.
export const DEFAULT_MAP_CENTER = { lat: -6.2088, lng: 106.8456 };

// Seed for the fallback position until the operator sets their own in Settings. The firmware
// substitutes nothing, so this dashboard is the sole owner of the decision.
// Kantor Lurah Pancoran, Jakarta Selatan.
export const DEFAULT_FALLBACK_LOCATION = { lat: -6.2487176, lng: 106.8409574 };

const env = import.meta.env;
const splitList = (value) =>
  (value || "")
    .split(",")
    .map((item) => item.trim())
    .filter(Boolean);

export const MQTT_TOPIC_PREFIX = env.VITE_MQTT_TOPIC_PREFIX || "resqpack/v1/devices";
export const MQTT_TOPIC_FILTERS = [
  ...new Set(
    splitList(env.VITE_MQTT_TOPIC_FILTER || `${MQTT_TOPIC_PREFIX}/#`).map((topic) =>
      topic.endsWith("/") ? `${topic}#` : topic,
    ),
  ),
];
const ALL_BROKER_URLS = [
  ...new Set([...splitList(env.VITE_MQTT_BROKER), "wss://broker.hivemq.com:8884/mqtt"]),
];

// Browsers refuse plain ws:// from an HTTPS page, so those URLs would only waste a retry.
export const brokerUrlsFor = (pageProtocol) =>
  ALL_BROKER_URLS.filter((url) => pageProtocol !== "https:" || url.startsWith("wss://"));

// The demo device ID differs from the real vest's so a simulated alert is never mistaken for
// one of its own.
export const DEFAULT_DEMO_DEVICE_ID = "resqpack-demo-01";
export const DEFAULT_DEMO_ACCEL_G = 3.2;
export const DEMO_EVENT_TYPE = "CRASH_CONFIRMED";

// Tight enough to read the street, wide enough that a fallback position is not presented as
// metre accuracy.
export const ALERT_FOCUS_ZOOM = 16;

// Shared with the phone @media rule and --sheet-peek in index.css. If either pair drifts, the
// sheet and the map disagree about who owns the bottom of the screen.
export const MOBILE_BREAKPOINT_QUERY = "(max-width: 900px)";
export const MOBILE_SHEET_PEEK_PX = 284;

export const matchesMobile = () => window.matchMedia?.(MOBILE_BREAKPOINT_QUERY).matches === true;
export const prefersReducedMotion = () =>
  window.matchMedia?.("(prefers-reduced-motion: reduce)").matches === true;
