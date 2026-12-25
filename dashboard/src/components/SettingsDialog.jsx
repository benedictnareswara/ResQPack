import { useLayoutEffect, useRef, useState } from "react";
import Icon from "./Icon.jsx";
import { DEFAULT_FALLBACK_LOCATION } from "../lib/config.js";
import { isValidLat, isValidLng, sanitizeDeviceId } from "../lib/packets.js";

// Mounted only while open, so an abandoned edit never waits in the fields for next time.
export default function SettingsDialog({
  onClose,
  fallbackLocation,
  onSaveLocation,
  onShowLocation,
  demo,
  onDemoChange,
  onSendDemo,
  connected,
}) {
  const [lat, setLat] = useState(String(fallbackLocation.lat));
  const [lng, setLng] = useState(String(fallbackLocation.lng));
  const [error, setError] = useState("");
  const dialogRef = useRef(null);

  // showModal() brings the focus trap, Escape and the return of focus on close. A layout effect,
  // because its cleanup runs while the dialog is still in the page and can hand focus back.
  useLayoutEffect(() => {
    const dialog = dialogRef.current;
    dialog.showModal();
    return () => dialog.close();
  }, []);

  const save = (event) => {
    event.preventDefault();
    const next = { lat: Number(lat), lng: Number(lng) };
    // Number("") is 0, so an empty field would otherwise save as the equator.
    if (!lat.trim() || !lng.trim() || !isValidLat(next.lat) || !isValidLng(next.lng)) {
      setError("Latitude must be between −90 and 90, longitude between −180 and 180.");
      return;
    }
    setError("");
    onSaveLocation(next);
  };

  const reset = () => {
    setLat(String(DEFAULT_FALLBACK_LOCATION.lat));
    setLng(String(DEFAULT_FALLBACK_LOCATION.lng));
    setError("");
    onSaveLocation(DEFAULT_FALLBACK_LOCATION);
  };

  return (
    <dialog
      ref={dialogRef}
      className="modal"
      aria-labelledby="settings-title"
      onCancel={(event) => {
        event.preventDefault();
        onClose();
      }}
      // Only the backdrop reports the dialog itself as the target; its content fills the box.
      onClick={(event) => event.target === event.currentTarget && onClose()}
    >
      <div className="modal-header">
        <h2 id="settings-title">Settings</h2>
        <button className="nav-btn" onClick={onClose} aria-label="Close settings">
          <Icon name="close" size={14} />
        </button>
      </div>

      <form className="modal-section" onSubmit={save} noValidate>
        <h3>Default location</h3>
        <p className="modal-hint">
          Where an alert is placed when the vest has no satellite fix. It is a stand-in, not the
          vest&apos;s position.
        </p>
        <div className="field-row">
          <label className="field">
            <span>Latitude</span>
            <input
              type="text"
              inputMode="decimal"
              value={lat}
              onChange={(e) => setLat(e.target.value)}
              aria-invalid={error !== ""}
            />
          </label>
          <label className="field">
            <span>Longitude</span>
            <input
              type="text"
              inputMode="decimal"
              value={lng}
              onChange={(e) => setLng(e.target.value)}
              aria-invalid={error !== ""}
            />
          </label>
        </div>
        {error && (
          <p className="field-error" role="alert">
            {error}
          </p>
        )}
        <div className="modal-actions">
          <button type="submit" className="action-btn primary">
            Save location
          </button>
          <button type="button" className="action-btn" onClick={onShowLocation}>
            Show on map
          </button>
          <button type="button" className="action-btn" onClick={reset}>
            Reset
          </button>
        </div>
      </form>

      <section className="modal-section">
        <h3>Demo</h3>
        <p className="modal-hint">
          Publishes a simulated alert to the broker. Every dashboard on the same topics sounds its
          alarm. It carries no position, so it lands on the default location, and it is not
          retained, so a reload clears it from the active list.
        </p>
        <div className="field-row">
          <label className="field">
            <span>Device ID</span>
            <input
              type="text"
              value={demo.deviceId}
              onChange={(e) => onDemoChange({ deviceId: sanitizeDeviceId(e.target.value) })}
            />
          </label>
          <label className="field narrow">
            <span>Impact (g)</span>
            <input
              type="number"
              step="0.1"
              min="0"
              value={demo.accelG}
              onChange={(e) => onDemoChange({ accelG: Number(e.target.value) })}
            />
          </label>
        </div>
        <div className="modal-actions">
          <button
            className="action-btn primary"
            onClick={onSendDemo}
            disabled={!connected || !demo.deviceId}
          >
            Send simulated alert
          </button>
        </div>
        {!connected && <p className="modal-hint">Waiting for the broker connection.</p>}
        {!demo.deviceId && (
          <p className="modal-hint">Enter a device ID: letters, numbers, hyphens, underscores.</p>
        )}
      </section>
    </dialog>
  );
}
