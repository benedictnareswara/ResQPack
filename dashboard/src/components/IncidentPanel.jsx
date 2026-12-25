import { useRef, useState } from "react";
import Icon from "./Icon.jsx";
import { MOBILE_SHEET_PEEK_PX } from "../lib/config.js";
import { elapsedSeverity, formatDateTime, formatElapsed } from "../lib/format.js";
import { showsGpsLock, shownIncidentBadge, shownIncidentLabel } from "../lib/presentation.js";

// Below this a drag is a tap that wandered.
const TAP_SLOP_PX = 48;

function InfoRow({ label, tone = "", children }) {
  return (
    <div className="info-row">
      <span className="info-label">{label}</span>
      <span className={`info-value ${tone}`}>{children}</span>
    </div>
  );
}

function IncidentDetail({ incident, now, onResolve }) {
  const elapsed = now - incident.anchorMs;
  const locked = showsGpsLock(incident);
  const origin = shownIncidentBadge(incident.event) === "Manual" ? "since alert" : "since impact";
  return (
    <div className="right-panel-body">
      <div className={`elapsed-stat ${elapsedSeverity(elapsed)}`}>
        <div className="elapsed-stat-value">{formatElapsed(elapsed)}</div>
        <div className="elapsed-stat-label">{incident.clockSynced ? origin : "since received"}</div>
      </div>

      {!incident.clockSynced && (
        <div className="panel-note">
          The vest did not send a usable time, so this counts from when the alert arrived here.
        </div>
      )}

      <div className="info-card">
        <h3 className="info-card-title">Device information</h3>
        <InfoRow label="Device ID">{incident.deviceId}</InfoRow>
        <InfoRow label="Status" tone="critical">
          {shownIncidentLabel(incident.event)}
        </InfoRow>
        <InfoRow label="Impact">
          {incident.accelG > 0 ? `${incident.accelG.toFixed(2)} g` : "Not reported"}
        </InfoRow>
        <InfoRow label={incident.clockSynced ? "Detected at" : "Received at"}>
          {formatDateTime(incident.timestamp)}
        </InfoRow>
      </div>

      <div className="info-card">
        <h3 className="info-card-title">Location data</h3>
        <InfoRow label="Latitude">{incident.lat.toFixed(6)}</InfoRow>
        <InfoRow label="Longitude">{incident.lng.toFixed(6)}</InfoRow>
        <InfoRow label="GPS" tone={locked ? "" : "warn"}>
          {locked ? "GPS lock" : "No fix, default location"}
        </InfoRow>
        {incident.ageMs !== null && locked && (
          <InfoRow label="Fix age">{(incident.ageMs / 1000).toFixed(1)} s</InfoRow>
        )}
      </div>

      {!locked && (
        <div className="panel-note warn">
          The vest had no satellite fix. This is the default location from Settings, not where the
          vest is.
        </div>
      )}

      <div className="actions-group">
        <a
          className="action-btn primary"
          href={`https://www.google.com/maps?q=${incident.lat},${incident.lng}`}
          target="_blank"
          rel="noopener noreferrer"
        >
          <Icon name="external" />
          Open in Google Maps
        </a>
        <button className="action-btn resolve" onClick={() => onResolve(incident)}>
          Resolve incident
        </button>
      </div>
    </div>
  );
}

// The right-hand column on a desktop, a draggable sheet on a phone. Rendered at every width so
// crossing the breakpoint mid-alert never remounts it.
export default function IncidentPanel({ incident, now, open, onOpenChange, onResolve }) {
  // Two resting positions only. The map pads its camera by the peek height, so the sheet must
  // not settle anywhere in between.
  const [dragPx, setDragPx] = useState(null);
  const dragRef = useRef(null);
  const panelRef = useRef(null);

  const travelPx = () => Math.max(0, panelRef.current.offsetHeight - MOBILE_SHEET_PEEK_PX);

  const onPointerDown = (event) => {
    event.currentTarget.setPointerCapture(event.pointerId);
    dragRef.current = { startY: event.clientY, moved: 0 };
    setDragPx(open ? 0 : travelPx());
  };
  const onPointerMove = (event) => {
    const drag = dragRef.current;
    if (!drag) return;
    const travel = travelPx();
    drag.moved = event.clientY - drag.startY;
    // 0 is fully open, `travel` is the resting peek.
    setDragPx(Math.min(travel, Math.max(0, (open ? 0 : travel) + drag.moved)));
  };
  const onPointerUp = () => {
    const drag = dragRef.current;
    if (!drag) return;
    onOpenChange(Math.abs(drag.moved) < TAP_SLOP_PX ? !open : drag.moved < 0);
    dragRef.current = null;
    setDragPx(null);
  };

  return (
    <aside
      ref={panelRef}
      className={`right-panel ${incident ? "" : "empty"} ${open ? "open" : ""} ${dragPx !== null ? "dragging" : ""}`}
      // Inline transform only while dragging; the class owns the settle.
      style={dragPx === null ? undefined : { transform: `translateY(${dragPx}px)` }}
      aria-label="Incident details"
    >
      {/* The grabber alone takes the gesture: the panel body scrolls, and dragging both is
          what makes sheets feel broken on iOS. */}
      <button
        className="sheet-grabber"
        aria-label={open ? "Collapse incident details" : "Expand incident details"}
        aria-expanded={open}
        onPointerDown={onPointerDown}
        onPointerMove={onPointerMove}
        onPointerUp={onPointerUp}
        onPointerCancel={onPointerUp}
        // detail is 0 for a keyboard click; pointer taps are already handled above.
        onClick={(event) => event.detail === 0 && onOpenChange(!open)}
      >
        <span className="sheet-grabber-bar" />
      </button>

      <div className="right-panel-header">
        <h2>Incident Command</h2>
      </div>

      {incident ? (
        <IncidentDetail incident={incident} now={now} onResolve={onResolve} />
      ) : (
        <div className="empty-panel tall">
          <h2>No incident selected</h2>
          <p>Select an active incident to see its details and resolve it.</p>
        </div>
      )}
    </aside>
  );
}
