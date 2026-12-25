const ELAPSED_WARN_MS = 5 * 60 * 1000;
const ELAPSED_CRITICAL_MS = 15 * 60 * 1000;

export const formatTime = (date) =>
  new Date(date).toLocaleTimeString([], {
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  });

export const formatDateTime = (date) =>
  new Date(date).toLocaleString([], {
    month: "short",
    day: "numeric",
    hour: "2-digit",
    minute: "2-digit",
    second: "2-digit",
  });

const pad2 = (n) => String(n).padStart(2, "0");

// "0:04", "4:12", "1:02:33", then "3d 4h".
export const formatElapsed = (ms) => {
  const total = Math.max(0, Math.floor(ms / 1000));
  const seconds = total % 60;
  const minutes = Math.floor(total / 60) % 60;
  const hours = Math.floor(total / 3600);
  if (hours >= 24) return `${Math.floor(hours / 24)}d ${hours % 24}h`;
  return hours > 0 ? `${hours}:${pad2(minutes)}:${pad2(seconds)}` : `${minutes}:${pad2(seconds)}`;
};

export const formatLastSeen = (ms) => {
  const seconds = Math.max(0, Math.floor(ms / 1000));
  if (seconds < 5) return "just now";
  if (seconds < 60) return `${seconds}s ago`;
  const minutes = Math.floor(seconds / 60);
  if (minutes < 60) return `${minutes}m ago`;
  return `${Math.floor(minutes / 60)}h ago`;
};

export const elapsedSeverity = (ms) => {
  if (ms >= ELAPSED_CRITICAL_MS) return "critical";
  if (ms >= ELAPSED_WARN_MS) return "warn";
  return "normal";
};
