// The device roster: a plain object keyed by device ID, updated immutably.

// The Last Will only fires once the broker's keepalive expires, so the client keeps its own
// timeout to catch a device that vanished quietly. The heartbeat is every 30 s.
export const DEVICE_STALE_MS = 90 * 1000;
export const DEVICE_LIMIT = 200;

const existing = (devices, deviceId) =>
  Object.hasOwn(devices, deviceId) ? devices[deviceId] : { online: false, lastSeen: null };

const put = (devices, deviceId, device) => {
  const next = { ...devices, [deviceId]: device };
  const ids = Object.keys(next);
  if (ids.length <= DEVICE_LIMIT) return next;
  // Anyone can invent device IDs. The least recently heard goes first; a real vest is back
  // with its next heartbeat.
  const evicted = ids
    .filter((id) => id !== deviceId)
    .reduce((oldest, id) => (next[id].updatedMs < next[oldest].updatedMs ? id : oldest));
  delete next[evicted];
  return next;
};

// lastSeen is only moved by messages the device just sent. A replayed status says what the
// device last reported, and a Last Will is sent by the broker.
export const applyStatus = (devices, { deviceId, ...status }, { retained, nowMs }) => {
  const heard = !retained && status.online;
  return put(devices, deviceId, {
    ...status,
    lastSeen: heard ? nowMs : existing(devices, deviceId).lastSeen,
    updatedMs: nowMs,
  });
};

export const applyLiveEvent = (devices, deviceId, nowMs) =>
  put(devices, deviceId, {
    ...existing(devices, deviceId),
    online: true,
    lastSeen: nowMs,
    updatedMs: nowMs,
  });

export const markStaleDevices = (devices, nowMs) => {
  const isStale = (device) => device.online && nowMs - device.updatedMs > DEVICE_STALE_MS;
  if (!Object.values(devices).some(isStale)) return devices;
  return Object.fromEntries(
    Object.entries(devices).map(([id, device]) => [
      id,
      isStale(device) ? { ...device, online: false } : device,
    ]),
  );
};

// What stops an online vest from detecting a crash, or null. Older firmware reports neither
// field, which is not a fault.
export const deviceFault = (device) => {
  if (!device.online) return null;
  // A silent Mega also makes its last sensor report worthless, so it is checked first.
  if (device.mega === false) {
    return {
      title: "Vest controller not responding",
      detail: "Crashes and button presses will not reach this dashboard.",
    };
  }
  if (device.sensor === false) {
    return {
      title: "Crash sensor not working",
      detail: "Crashes will not be detected. Only the vest button can raise an alert.",
    };
  }
  return null;
};
