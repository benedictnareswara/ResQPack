import { useState } from "react";
import Icon from "./Icon.jsx";
import { PRESENT_ALL_FIXES_AS_LOCKED, shownIncidentLabel } from "../lib/presentation.js";

function CopyCoordinates({ lat, lng }) {
  const [copied, setCopied] = useState(false);
  const text = `${lat.toFixed(6)}, ${lng.toFixed(6)}`;
  const copy = () =>
    navigator.clipboard
      ?.writeText(text)
      .then(() => {
        setCopied(true);
        setTimeout(() => setCopied(false), 2000);
      })
      .catch(() => {});
  return (
    <>
      <span className="coord-display">{text}</span>
      <button className={`copy-btn ${copied ? "copied" : ""}`} onClick={copy}>
        {copied ? "Copied" : "Copy"}
      </button>
    </>
  );
}

function AlertBanner({ alerts, onAcknowledge }) {
  const newest = alerts.at(-1);
  const others = alerts.length - 1;
  return (
    <div className="alert-banner">
      <span className="alert-banner-pulse" aria-hidden="true" />
      <div className="alert-banner-text">
        <strong>{shownIncidentLabel(newest.event)}</strong>
        <span className="alert-banner-device">{newest.deviceId}</span>
        {others > 0 && <span>and {others} more not acknowledged</span>}
      </div>
      <button className="alert-banner-ack" onClick={onAcknowledge}>
        {others > 0 ? "Acknowledge all" : "Acknowledge"}
      </button>
    </div>
  );
}

export default function MapPanel({
  containerRef,
  alerts,
  onAcknowledge,
  openCount,
  onlineCount,
  faultCount,
  connected,
  onShowDevices,
  coords,
  onFitAll,
}) {
  return (
    <main className="center-panel">
      <div className="map-status-bar">
        <div className="map-status-left">
          {openCount > 0 && <div className="status-chip crash">{openCount} active</div>}
          {!connected && <div className="status-chip warn">Not receiving alerts</div>}
          {connected && openCount === 0 && <div className="status-chip">No active alerts</div>}
          <div className="status-chip">{onlineCount} online</div>
          {faultCount > 0 && (
            <button className="status-chip warn" onClick={onShowDevices}>
              {faultCount === 1 ? "1 vest fault" : `${faultCount} vest faults`}
            </button>
          )}
        </div>
        <div className="map-status-right">{coords && <CopyCoordinates {...coords} />}</div>
      </div>

      <div className={`map-container ${alerts.length > 0 ? "alerting" : ""}`}>
        <div id="map" ref={containerRef}></div>

        {alerts.length > 0 && <AlertBanner alerts={alerts} onAcknowledge={onAcknowledge} />}

        {openCount > 1 && (
          <button
            className="map-fit-btn"
            onClick={onFitAll}
            title="Fit all incidents"
            aria-label="Fit all incidents"
          >
            <Icon name="fit" />
          </button>
        )}

        <div className="map-legend">
          <div className="map-legend-title">Legend</div>
          <div className="map-legend-item">
            <span className="legend-dot live"></span>Live incident
          </div>
          {!PRESENT_ALL_FIXES_AS_LOCKED && (
            <div className="map-legend-item">
              <span className="legend-dot live unlocked"></span>No GPS fix, default location
            </div>
          )}
          <div className="map-legend-item">
            <span className="legend-dot history"></span>Historical
          </div>
          <div className="map-legend-item">
            <span className="legend-dot resolved"></span>Resolved
          </div>
        </div>
      </div>
    </main>
  );
}
