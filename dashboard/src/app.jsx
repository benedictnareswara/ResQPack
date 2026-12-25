import { useCallback, useEffect, useRef, useState, useSyncExternalStore } from "react";
import IncidentPanel from "./components/IncidentPanel.jsx";
import MapPanel from "./components/MapPanel.jsx";
import SettingsDialog from "./components/SettingsDialog.jsx";
import Sidebar from "./components/Sidebar.jsx";
import Toasts from "./components/Toasts.jsx";
import TopNav from "./components/TopNav.jsx";
import {
  notifyIncident,
  useNotificationPermission,
  useSiren,
  useTitleAlert,
} from "./hooks/useAlarm.js";
import { useIncidentMap } from "./hooks/useIncidentMap.js";
import { useIncidents } from "./hooks/useIncidents.js";
import { useMqtt } from "./hooks/useMqtt.js";
import {
  DEFAULT_DEMO_ACCEL_G,
  DEFAULT_DEMO_DEVICE_ID,
  DEFAULT_FALLBACK_LOCATION,
  DEMO_EVENT_TYPE,
  MOBILE_BREAKPOINT_QUERY,
  MQTT_TOPIC_PREFIX,
  matchesMobile,
} from "./lib/config.js";
import { applyLiveEvent, applyStatus, deviceFault, markStaleDevices } from "./lib/devices.js";
import { formatTime } from "./lib/format.js";
import {
  isValidLat,
  isValidLng,
  normalizeCrashPacket,
  normalizeStatusPacket,
  sanitizeDeviceId,
} from "./lib/packets.js";
import { shownIncidentLabel } from "./lib/presentation.js";
import { loadPrefs, loadTheme, savePrefs, saveTheme } from "./lib/storage.js";

const DEVICE_SWEEP_MS = 15000;
const DEMO_ECHO_TIMEOUT_MS = 5000;
const TOAST_LIMIT = 4;

// "map" is the bare map and exists only in the phone's bottom bar.
const MOBILE_VIEWS = [
  { id: "active", label: "Alerts" },
  { id: "map", label: "Map" },
  { id: "devices", label: "Devices" },
  { id: "history", label: "History" },
];

const subscribeToMobile = (onChange) => {
  const query = window.matchMedia?.(MOBILE_BREAKPOINT_QUERY);
  query?.addEventListener("change", onChange);
  return () => query?.removeEventListener("change", onChange);
};

const initialPrefs = () => {
  const { muted, fallbackLat, fallbackLng, demoDeviceId, demoAccelG } = loadPrefs();
  return {
    muted: muted === true,
    fallback:
      isValidLat(fallbackLat) && isValidLng(fallbackLng)
        ? { lat: fallbackLat, lng: fallbackLng }
        : DEFAULT_FALLBACK_LOCATION,
    demo: {
      deviceId: sanitizeDeviceId(demoDeviceId) || DEFAULT_DEMO_DEVICE_ID,
      accelG: Number.isFinite(demoAccelG) ? demoAccelG : DEFAULT_DEMO_ACCEL_G,
    },
  };
};

export default function App() {
  const [theme, setTheme] = useState(loadTheme);
  useEffect(() => {
    document.documentElement.setAttribute("data-theme", theme);
    saveTheme(theme);
  }, [theme]);

  const [prefs, setPrefs] = useState(initialPrefs);
  const { muted, fallback, demo } = prefs;
  useEffect(() => {
    savePrefs({
      muted,
      fallbackLat: fallback.lat,
      fallbackLng: fallback.lng,
      demoDeviceId: demo.deviceId,
      demoAccelG: demo.accelG,
    });
  }, [muted, fallback, demo]);

  const { incidents, history, receive, resolve, acknowledge } = useIncidents();
  // Every alarm cue (siren, vignette, banner, marker rings, title) reads this one list, so
  // they always agree on whether something still needs attention.
  const unacknowledged = incidents.filter((incident) => !incident.acknowledged);
  const alerting = unacknowledged.length > 0;

  const [devices, setDevices] = useState({});
  const map = useIncidentMap(incidents);
  const { focusAlert, flyTo } = map;

  const isMobile = useSyncExternalStore(subscribeToMobile, matchesMobile);
  const [activeTab, setActiveTab] = useState("active");
  // After a reload the newest alert is one click from Resolve again, as when it arrived.
  const [selectedIncidentId, setSelectedIncidentId] = useState(
    () => (unacknowledged.at(-1) ?? incidents.at(-1))?.id ?? null,
  );
  const [selectedHistoryId, setSelectedHistoryId] = useState(null);
  const [sheetOpen, setSheetOpen] = useState(false);
  const [settingsOpen, setSettingsOpen] = useState(false);
  const [coords, setCoords] = useState(null);
  const [announcement, setAnnouncement] = useState("");

  const [toasts, setToasts] = useState([]);
  const nextToastIdRef = useRef(0);
  const addToast = useCallback((toast) => {
    const id = ++nextToastIdRef.current;
    setToasts((prev) => [...prev, { ...toast, id }].slice(-TOAST_LIMIT));
  }, []);
  const dismissToast = useCallback(
    (id) => setToasts((prev) => prev.filter((toast) => toast.id !== id)),
    [],
  );

  // One clock drives every elapsed readout, and ages out devices whose heartbeat stopped.
  const [now, setNow] = useState(() => Date.now());
  const hasIncidents = incidents.length > 0;
  useEffect(() => {
    const tick = () => {
      setNow(Date.now());
      setDevices((prev) => markStaleDevices(prev, Date.now()));
    };
    tick();
    const id = setInterval(tick, hasIncidents ? 1000 : DEVICE_SWEEP_MS);
    return () => clearInterval(id);
  }, [hasIncidents]);

  // The sequence number of a simulated alert still on its way to the broker and back. The
  // siren starts on the press, because the round trip is unbounded on a bad connection.
  const [pendingDemoSeq, setPendingDemoSeq] = useState(null);
  const siren = useSiren(!muted && (alerting || pendingDemoSeq !== null));
  useNotificationPermission();
  useTitleAlert(unacknowledged.at(-1)?.deviceId);

  const raiseAlert = (incident) => {
    const label = shownIncidentLabel(incident.event);
    setNow(Date.now());
    addToast({
      type: "crash",
      title: label,
      deviceId: incident.deviceId,
      detail: formatTime(incident.timestamp),
      duration: 12000,
    });
    setAnnouncement(`${label} from device ${incident.deviceId}, ${formatTime(incident.timestamp)}`);
    notifyIncident(incident, () => selectIncident(incident));

    // The newest alert takes the tab, the selection and the camera, so Resolve is one click
    // away the moment it lands. On the phone it lands on the map with the sheet at rest.
    setSettingsOpen(false);
    setActiveTab(matchesMobile() ? "map" : "active");
    setSelectedIncidentId(incident.id);
    setCoords({ lat: incident.lat, lng: incident.lng });
    focusAlert(incident);
  };

  const handleMessage = (raw, topic, retained) => {
    if (topic.endsWith("/status")) {
      const status = normalizeStatusPacket(raw, topic);
      if (status) setDevices((prev) => applyStatus(prev, status, { retained, nowMs: Date.now() }));
      return;
    }

    const packet = normalizeCrashPacket(raw, topic, fallback);
    if (!packet) return;
    if (!retained) setDevices((prev) => applyLiveEvent(prev, packet.deviceId, Date.now()));
    const isDemoEcho = packet.seq === pendingDemoSeq && packet.deviceId === demo.deviceId;
    if (isDemoEcho) setPendingDemoSeq(null);

    const { kind, incident, isOpen } = receive(packet, retained);
    if (kind === "new") {
      raiseAlert(incident);
    } else if (isOpen) {
      // A replay fills the lists silently and never moves the camera. It claims the selection
      // only when nothing is selected, so it cannot take the panel from an operator at work.
      setSelectedIncidentId((prev) => prev ?? incident.id);
      setCoords((prev) => prev ?? { lat: incident.lat, lng: incident.lng });
    }
  };
  const connection = useMqtt(handleMessage);
  const connected = connection.state === "connected";

  useEffect(() => {
    if (pendingDemoSeq === null) return undefined;
    const id = setTimeout(() => {
      setPendingDemoSeq(null);
      addToast({
        type: "warn",
        title: "Simulated alert did not come back",
        detail: "The broker has not confirmed it. Check the connection and try again.",
        duration: 6000,
      });
    }, DEMO_ECHO_TIMEOUT_MS);
    return () => clearTimeout(id);
  }, [pendingDemoSeq, addToast]);

  // Opening an incident counts as having seen it. It does not resolve anything.
  const selectIncident = (incident) => {
    setSelectedIncidentId(incident.id);
    setSheetOpen(true);
    acknowledge(incident.id);
    setCoords({ lat: incident.lat, lng: incident.lng });
    flyTo(incident);
  };

  const resolveIncident = (incident) => {
    resolve(incident);
    setSelectedIncidentId(null);
    setSheetOpen(false);
    addToast({
      type: "success",
      title: "Incident resolved",
      deviceId: incident.deviceId,
      detail: "moved to History",
      duration: 4000,
    });
  };

  const showOnMap = ({ lat, lng }) => {
    setCoords({ lat, lng });
    setSheetOpen(false);
    if (matchesMobile()) setActiveTab("map");
  };

  const showHistoryEntry = (entry) => {
    setSelectedHistoryId(entry.id);
    showOnMap(entry);
    map.showHistoryEntry(entry);
  };

  const saveFallbackLocation = (location) => {
    setPrefs((prev) => ({ ...prev, fallback: location }));
    addToast({
      type: "success",
      title: "Default location saved",
      detail: `${location.lat.toFixed(6)}, ${location.lng.toFixed(6)}`,
      duration: 4000,
    });
  };

  // Seeded from the clock so each session's simulated events get their own numbers.
  const demoSeqRef = useRef(Date.now() % 1000000);
  const sendDemoAlert = () => {
    const seq = ++demoSeqRef.current;
    setPendingDemoSeq(seq);
    // The same shape the ESP32 publishes, without a fix, so it exercises the default location.
    const payload = {
      device: demo.deviceId,
      seq,
      event: DEMO_EVENT_TYPE,
      valid: 0,
      lat: 0,
      lon: 0,
      ts_ms: Date.now(),
      received_ms: Math.round(performance.now()),
      age_ms: 0,
      accel_g: demo.accelG,
    };
    connection.publish(`${MQTT_TOPIC_PREFIX}/${demo.deviceId}/events`, JSON.stringify(payload));
    setSettingsOpen(false);
  };

  const deviceList = Object.values(devices);
  const faultCount = deviceList.filter(deviceFault).length;

  return (
    <div className="dashboard-root">
      <Toasts toasts={toasts} onDismiss={dismissToast} />
      {alerting && <div className="alert-vignette" aria-hidden="true" />}
      <div className="sr-only" role="alert">
        {announcement}
      </div>

      {settingsOpen && (
        <SettingsDialog
          onClose={() => setSettingsOpen(false)}
          fallbackLocation={fallback}
          onSaveLocation={saveFallbackLocation}
          onShowLocation={() => {
            setSettingsOpen(false);
            showOnMap(fallback);
            flyTo(fallback);
          }}
          demo={demo}
          onDemoChange={(change) =>
            setPrefs((prev) => ({ ...prev, demo: { ...prev.demo, ...change } }))
          }
          onSendDemo={sendDemoAlert}
          connected={connected}
        />
      )}

      <TopNav
        connection={connection}
        soundBlocked={siren.blocked}
        onTestSound={siren.test}
        muted={muted}
        onToggleMute={() => setPrefs((prev) => ({ ...prev, muted: !prev.muted }))}
        theme={theme}
        onToggleTheme={() => setTheme((prev) => (prev === "dark" ? "light" : "dark"))}
        onOpenSettings={() => setSettingsOpen(true)}
      />

      {/* data-alerting shifts the phone's list panes out from under the banner. */}
      <div className="main-content" data-alerting={alerting}>
        <Sidebar
          tab={activeTab === "map" ? "active" : activeTab}
          onTabChange={setActiveTab}
          hidden={isMobile && activeTab === "map"}
          incidents={incidents}
          devices={devices}
          history={history}
          now={now}
          connected={connected}
          selectedIncidentId={selectedIncidentId}
          onSelectIncident={selectIncident}
          selectedHistoryId={selectedHistoryId}
          onShowHistory={showHistoryEntry}
        />
        <MapPanel
          containerRef={map.containerRef}
          alerts={unacknowledged}
          onAcknowledge={() => acknowledge()}
          openCount={incidents.length}
          onlineCount={deviceList.filter((device) => device.online).length}
          faultCount={faultCount}
          connected={connected}
          onShowDevices={() => setActiveTab("devices")}
          coords={coords}
          onFitAll={map.fitAll}
        />
        <IncidentPanel
          incident={incidents.find((incident) => incident.id === selectedIncidentId)}
          now={now}
          open={sheetOpen}
          onOpenChange={setSheetOpen}
          onResolve={resolveIncident}
        />
      </div>

      <nav className="mobile-bar" aria-label="Views">
        {MOBILE_VIEWS.map((view) => (
          <button
            key={view.id}
            aria-current={activeTab === view.id}
            onClick={() => {
              setActiveTab(view.id);
              // An expanded sheet would cover the view that was just asked for.
              setSheetOpen(false);
            }}
          >
            {view.label}
            {view.id === "active" && hasIncidents && (
              <span className="mobile-bar-count">{incidents.length}</span>
            )}
            {view.id === "devices" && faultCount > 0 && (
              <span className="mobile-bar-count warn">
                {faultCount === 1 ? "1 fault" : `${faultCount} faults`}
              </span>
            )}
          </button>
        ))}
      </nav>
    </div>
  );
}
