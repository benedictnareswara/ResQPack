import { useCallback, useEffect, useRef } from "react";
import L from "leaflet";
import {
  ALERT_FOCUS_ZOOM,
  DEFAULT_MAP_CENTER,
  MOBILE_SHEET_PEEK_PX,
  matchesMobile,
  prefersReducedMotion,
} from "../lib/config.js";
import { showsGpsLock, shownIncidentLabel } from "../lib/presentation.js";

// Built as DOM, never as an HTML string: device IDs arrive from a public broker.
const buildPopupContent = (incident, label) => {
  const root = document.createElement("div");
  root.className = "map-popup";
  const addLine = (tag, text, className = "") => {
    const line = document.createElement(tag);
    line.className = className;
    line.textContent = text;
    root.appendChild(line);
  };
  addLine("strong", label);
  addLine("div", `Device: ${incident.deviceId}`);
  addLine("div", `${incident.lat.toFixed(6)}, ${incident.lng.toFixed(6)}`);
  if (!showsGpsLock(incident)) {
    addLine("div", "No GPS fix. This is the default location.", "map-popup-note");
  }
  return root;
};

const createMarker = (incident, type, label) =>
  L.marker([incident.lat, incident.lng], {
    title: `${label}, ${incident.deviceId}`,
    icon: L.divIcon({
      className: "custom-marker",
      // Static markup: `type` is one of our own literals, nothing here comes from a payload.
      // Every marker carries the ring; only .map-container.alerting animates it.
      html: `<div class="marker-${type}${showsGpsLock(incident) ? "" : " unlocked"}"><span class="marker-ring"></span></div>`,
      iconSize: [20, 20],
      iconAnchor: [10, 10],
    }),
  }).bindPopup(buildPopupContent(incident, label));

// Owns the Leaflet map and keeps one live marker per open incident.
export function useIncidentMap(incidents) {
  const containerRef = useRef(null);
  const mapRef = useRef(null);
  const liveMarkersRef = useRef(new Map());
  const historyMarkerRef = useRef(null);

  useEffect(() => {
    const map = L.map(containerRef.current, {
      center: [DEFAULT_MAP_CENTER.lat, DEFAULT_MAP_CENTER.lng],
      zoom: 13,
      zoomControl: false,
    });
    L.control.zoom({ position: "topright" }).addTo(map);
    // Standard OSM tiles need no API key. Dark mode inverts them in CSS.
    L.tileLayer("https://tile.openstreetmap.org/{z}/{x}/{y}.png", {
      attribution:
        '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors',
      maxZoom: 19,
    }).addTo(map);
    mapRef.current = map;

    // Leaflet caches the container size, so tiles go blank after a breakpoint change or a
    // phone rotation until it re-measures.
    const observer = new ResizeObserver(() => map.invalidateSize());
    observer.observe(containerRef.current);

    const liveMarkers = liveMarkersRef.current;
    return () => {
      observer.disconnect();
      map.remove();
      mapRef.current = null;
      liveMarkers.clear();
      historyMarkerRef.current = null;
    };
  }, []);

  useEffect(() => {
    const map = mapRef.current;
    const markers = liveMarkersRef.current;
    const openIds = new Set(incidents.map((incident) => incident.id));
    markers.forEach((marker, id) => {
      if (openIds.has(id)) return;
      marker.remove();
      markers.delete(id);
    });
    incidents.forEach((incident) => {
      if (markers.has(incident.id)) return;
      const marker = createMarker(incident, "live", shownIncidentLabel(incident.event));
      markers.set(incident.id, marker.addTo(map));
    });
  }, [incidents]);

  const flyTo = useCallback(({ lat, lng }, zoom = ALERT_FOCUS_ZOOM) => {
    const map = mapRef.current;
    if (prefersReducedMotion()) map.setView([lat, lng], zoom);
    else map.flyTo([lat, lng], zoom, { duration: 1.2 });
  }, []);

  // On the phone the sheet covers the bottom of the map, so a centred flyTo would put the
  // marker underneath it. flyToBounds is the Leaflet call that takes padding, and one-point
  // bounds with maxZoom give the same framing.
  const focusAlert = useCallback(
    ({ lat, lng }) => {
      if (!matchesMobile()) {
        flyTo({ lat, lng });
        return;
      }
      const map = mapRef.current;
      const bounds = L.latLngBounds([lat, lng], [lat, lng]);
      const options = {
        maxZoom: ALERT_FOCUS_ZOOM,
        paddingBottomRight: [0, MOBILE_SHEET_PEEK_PX],
      };
      if (prefersReducedMotion()) map.fitBounds(bounds, options);
      else map.flyToBounds(bounds, { ...options, duration: 1.2 });
    },
    [flyTo],
  );

  const showHistoryEntry = useCallback(
    (entry) => {
      historyMarkerRef.current?.remove();
      const type = entry.status === "RESOLVED" ? "resolved" : "history";
      historyMarkerRef.current = createMarker(entry, type, shownIncidentLabel(entry.status))
        .addTo(mapRef.current)
        .openPopup();
      focusAlert(entry);
    },
    [focusAlert],
  );

  const fitAll = () =>
    mapRef.current.fitBounds(L.latLngBounds(incidents.map(({ lat, lng }) => [lat, lng])), {
      padding: [48, 48],
      maxZoom: 16,
    });

  return { containerRef, flyTo, focusAlert, showHistoryEntry, fitAll };
}
