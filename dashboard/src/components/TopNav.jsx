import Icon from "./Icon.jsx";
import { MQTT_TOPIC_FILTERS } from "../lib/config.js";

const CONNECTION_LABELS = {
  connected: "Connected",
  connecting: "Connecting…",
  disconnected: "Offline",
};

export default function TopNav({
  connection,
  soundBlocked,
  onTestSound,
  muted,
  onToggleMute,
  theme,
  onToggleTheme,
  onOpenSettings,
}) {
  const muteLabel = muted ? "Unmute alert sound" : "Mute alert sound";
  return (
    <nav className="top-nav" aria-label="Dashboard controls">
      <h1 className="brand-title">ResQPack</h1>

      <div className="top-nav-actions">
        <div
          className={`connection-indicator ${connection.state}`}
          role="status"
          title={`MQTT broker: ${connection.brokerUrl || "not configured"}\nTopics: ${MQTT_TOPIC_FILTERS.join(", ")}`}
        >
          <span className="connection-dot"></span>
          {CONNECTION_LABELS[connection.state]}
        </div>

        {/* Takes the mute button's place, since there is nothing to mute until sound works.
            The click is itself the gesture the browser wants, and the test tone confirms it. */}
        {soundBlocked && !muted ? (
          <button
            className="nav-btn alert-blocked"
            onClick={onTestSound}
            title="The browser is blocking the alarm sound"
          >
            Enable sound
          </button>
        ) : (
          <button
            className={`nav-btn ${muted ? "active" : ""}`}
            onClick={onToggleMute}
            title={muteLabel}
            aria-label={muteLabel}
          >
            <Icon name={muted ? "volumeOff" : "volumeOn"} />
          </button>
        )}

        <button
          className="nav-btn"
          onClick={onToggleTheme}
          title={theme === "dark" ? "Use light theme" : "Use dark theme"}
          aria-label={theme === "dark" ? "Use light theme" : "Use dark theme"}
        >
          <Icon name={theme === "dark" ? "sun" : "moon"} />
        </button>

        <button
          className="nav-btn"
          onClick={onOpenSettings}
          title="Settings and demo"
          aria-label="Open settings"
          aria-haspopup="dialog"
        >
          <Icon name="settings" />
        </button>
      </div>
    </nav>
  );
}
