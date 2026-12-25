import { useState } from "react";
import { deviceFault } from "../lib/devices.js";
import { elapsedSeverity, formatDateTime, formatElapsed, formatLastSeen } from "../lib/format.js";
import { showsGpsLock, shownIncidentBadge } from "../lib/presentation.js";

function EmptyPanel({ title, children }) {
  return (
    <div className="empty-panel">
      <h2>{title}</h2>
      <p>{children}</p>
    </div>
  );
}

function IncidentCard({ incident, now, selected, onSelect }) {
  const elapsed = now - incident.anchorMs;
  return (
    <button
      className={`incident-card ${selected ? "selected" : ""} ${
        incident.acknowledged ? "" : "alerting"
      }`}
      onClick={() => onSelect(incident)}
    >
      <div className="incident-card-top">
        <span className={`incident-elapsed ${elapsedSeverity(elapsed)}`}>
          {formatElapsed(elapsed)}
        </span>
        <span className="incident-badge">{shownIncidentBadge(incident.event)}</span>
      </div>
      <div className="incident-device-id">{incident.deviceId}</div>
      <div className="incident-meta">
        {incident.accelG > 0 && <span className="meta-chip">{incident.accelG.toFixed(1)} g</span>}
        {!showsGpsLock(incident) && <span className="meta-chip warn">No GPS</span>}
        {incident.restored && (
          <span className="meta-chip muted" title="Replayed by the broker, so no alarm was sounded">
            restored
          </span>
        )}
      </div>
    </button>
  );
}

function DeviceRow({ deviceId, device, now }) {
  const fault = deviceFault(device);
  const seen =
    device.lastSeen === null
      ? device.online
        ? "waiting for a heartbeat"
        : "last seen unknown"
      : `seen ${formatLastSeen(now - device.lastSeen)}`;
  return (
    <div className={`device-row ${fault ? "fault" : ""}`}>
      <span
        className={`connection-dot ${fault ? "fault" : device.online ? "online" : "offline"}`}
      ></span>
      <div className="device-row-info">
        <div className="device-row-id">{deviceId}</div>
        <div className="device-row-meta">
          {device.online ? "Online" : "Offline"}, {seen}
          {device.dropped > 0 && `, ${device.dropped} dropped`}
        </div>
        {fault && (
          <div className="device-row-fault">
            <strong>{fault.title}</strong>
            <span>{fault.detail}</span>
          </div>
        )}
        {device.online && device.mega !== false && device.gps === false && (
          <div className="device-row-meta">No GPS fix. Alerts use the default location.</div>
        )}
      </div>
    </div>
  );
}

function HistoryCard({ entry, selected, onShow }) {
  const type = entry.status === "RESOLVED" ? "resolved" : "crash";
  return (
    <div className={`history-card ${selected ? "selected" : ""}`}>
      <span className={`history-dot ${type}`}></span>
      <div className="history-card-info">
        <div className="history-card-device">{entry.deviceId}</div>
        <div className="history-card-time">
          {formatDateTime(entry.timestamp)}
          {entry.clockSynced === false ? " (received)" : ""}
        </div>
      </div>
      <div className="history-card-actions">
        <span className={`history-badge ${type}`}>{shownIncidentBadge(entry.status)}</span>
        <button
          className="history-map-btn"
          onClick={() => onShow(entry)}
          aria-label={`Show ${entry.deviceId} on the map`}
        >
          Map
        </button>
      </div>
    </div>
  );
}

export default function Sidebar({
  tab,
  onTabChange,
  hidden,
  incidents,
  devices,
  history,
  now,
  connected,
  selectedIncidentId,
  onSelectIncident,
  selectedHistoryId,
  onShowHistory,
}) {
  const [search, setSearch] = useState("");
  const query = search.trim().toLowerCase();
  const matches = (deviceId) => deviceId.toLowerCase().includes(query);

  const shownIncidents = incidents.filter((incident) => matches(incident.deviceId)).reverse();
  const shownDevices = Object.entries(devices)
    .filter(([deviceId]) => matches(deviceId))
    .sort((a, b) => (b[1].lastSeen ?? 0) - (a[1].lastSeen ?? 0));
  const shownHistory = history.filter((entry) => matches(entry.deviceId));

  const tabs = [
    { id: "active", label: "Active", count: shownIncidents.length, tone: "critical" },
    { id: "devices", label: "Devices", count: shownDevices.length },
    { id: "history", label: "History", count: shownHistory.length },
  ];

  const onTabKeyDown = (event) => {
    const step = { ArrowRight: 1, ArrowLeft: -1 }[event.key];
    if (!step) return;
    const index = tabs.findIndex((item) => item.id === tab);
    const next = tabs[(index + step + tabs.length) % tabs.length].id;
    onTabChange(next);
    document.getElementById(`tab-${next}`).focus();
  };

  const noMatch = query && <EmptyPanel title="No matches">Nothing matches “{search}”.</EmptyPanel>;

  return (
    // On the phone this covers the map opaquely and the map tab hides it without unmounting.
    <aside className="left-sidebar" data-hidden={hidden} aria-label="Incidents and devices">
      <div className="search-bar">
        <input
          type="search"
          placeholder="Search by device…"
          value={search}
          onChange={(e) => setSearch(e.target.value)}
          aria-label="Search by device"
        />
      </div>

      <div className="sidebar-tabs" role="tablist" onKeyDown={onTabKeyDown}>
        {tabs.map((item) => (
          <button
            key={item.id}
            id={`tab-${item.id}`}
            role="tab"
            aria-selected={tab === item.id}
            aria-controls="sidebar-panel"
            tabIndex={tab === item.id ? 0 : -1}
            className={`sidebar-tab ${tab === item.id ? "active" : ""}`}
            onClick={() => onTabChange(item.id)}
          >
            {item.label}
            <span className={`tab-count ${item.count > 0 && item.tone ? item.tone : ""}`}>
              {item.count}
            </span>
          </button>
        ))}
      </div>

      <div
        id="sidebar-panel"
        className="sidebar-list"
        role="tabpanel"
        aria-labelledby={`tab-${tab}`}
      >
        {tab === "active" &&
          (shownIncidents.length > 0
            ? shownIncidents.map((incident) => (
                <IncidentCard
                  key={incident.id}
                  incident={incident}
                  now={now}
                  selected={incident.id === selectedIncidentId}
                  onSelect={onSelectIncident}
                />
              ))
            : noMatch ||
              (connected ? (
                <EmptyPanel title="No active alerts">Listening for new ones.</EmptyPanel>
              ) : (
                <EmptyPanel title="Not receiving alerts">
                  There is no broker connection. New alerts arrive once it is back.
                </EmptyPanel>
              )))}

        {tab === "devices" &&
          (shownDevices.length > 0
            ? shownDevices.map(([deviceId, device]) => (
                <DeviceRow key={deviceId} deviceId={deviceId} device={device} now={now} />
              ))
            : noMatch || (
                <EmptyPanel title="No devices yet">
                  Devices appear here once they publish a status heartbeat.
                </EmptyPanel>
              ))}

        {tab === "history" &&
          (shownHistory.length > 0
            ? shownHistory.map((entry) => (
                <HistoryCard
                  key={entry.id}
                  entry={entry}
                  selected={entry.id === selectedHistoryId}
                  onShow={onShowHistory}
                />
              ))
            : noMatch || (
                <EmptyPanel title="No incidents recorded">
                  Past incidents will collect here.
                </EmptyPanel>
              ))}
      </div>
    </aside>
  );
}
