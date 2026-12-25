import { useCallback, useEffect, useRef, useState } from "react";
import {
  classifyDelivery,
  incidentKey,
  ledgerFromHistory,
  recordDelivery,
} from "../lib/delivery.js";
import { acknowledge, addIncident, alertAnchor } from "../lib/incidents.js";
import { HISTORY_LIMIT, loadHistory, saveHistory } from "../lib/storage.js";

// Open incidents, history, and the ledger of everything already delivered. The ledger is a ref
// because each message must see the one before it, without waiting for a render.
export function useIncidents() {
  const [incidents, setIncidents] = useState([]);
  const [history, setHistory] = useState(loadHistory);
  const ledgerRef = useRef(null);
  const lastIdRef = useRef(0);
  if (ledgerRef.current === null) {
    ledgerRef.current = ledgerFromHistory(history);
    lastIdRef.current = history.reduce((max, entry) => Math.max(max, entry.id), 0);
  }

  useEffect(() => saveHistory(history), [history]);

  const addToHistory = useCallback(
    (entry) => setHistory((prev) => [entry, ...prev].slice(0, HISTORY_LIMIT)),
    [],
  );

  // Files one parsed packet and reports what it was, so the caller can decide what to sound.
  const receive = useCallback(
    (packet, retained) => {
      const arrivalMs = Date.now();
      const { kind, record: known } = classifyDelivery(ledgerRef.current, packet, {
        retained,
        arrivalMs,
      });

      const record = known ?? {
        id: ++lastIdRef.current,
        key: incidentKey(packet),
        deviceId: packet.deviceId,
        tsMs: packet.tsMs,
        receivedMs: packet.receivedMs,
        seenMs: arrivalMs,
        anchorMs: alertAnchor(packet, arrivalMs),
        resolved: false,
      };
      record.seenMs = arrivalMs;

      const incident = {
        ...packet,
        id: record.id,
        anchorMs: record.anchorMs,
        // An event without a trigger time shows when it first arrived, not when this copy did.
        timestamp: new Date(packet.tsMs ?? record.anchorMs).toISOString(),
        restored: kind !== "new",
        acknowledged: kind !== "new",
      };

      if (!known) {
        recordDelivery(ledgerRef.current, record);
        addToHistory({
          id: record.id,
          key: record.key,
          deviceId: packet.deviceId,
          lat: packet.lat,
          lng: packet.lng,
          timestamp: incident.timestamp,
          tsMs: packet.tsMs,
          receivedMs: packet.receivedMs,
          seenMs: arrivalMs,
          anchorMs: record.anchorMs,
          clockSynced: packet.clockSynced,
          gpsValid: packet.gpsValid,
          accelG: packet.accelG,
          status: packet.event,
          restored: incident.restored,
        });
      }
      // A known event returns to the open list after a reload, unless someone resolved it.
      const isOpen = kind !== "stale" && !record.resolved;
      if (isOpen) setIncidents((prev) => addIncident(prev, incident));
      return { kind, incident, isOpen };
    },
    [addToHistory],
  );

  const resolve = useCallback(
    (incident) => {
      const record = ledgerRef.current.find((known) => known.id === incident.id);
      if (record) record.resolved = true;
      setIncidents((prev) => prev.filter((open) => open.id !== incident.id));
      const nowMs = Date.now();
      addToHistory({
        id: ++lastIdRef.current,
        key: null,
        resolves: incident.id,
        deviceId: incident.deviceId,
        lat: incident.lat,
        lng: incident.lng,
        timestamp: new Date(nowMs).toISOString(),
        anchorMs: nowMs,
        clockSynced: true,
        gpsValid: incident.gpsValid,
        status: "RESOLVED",
      });
    },
    [addToHistory],
  );

  const acknowledgeIncident = useCallback(
    (id) => setIncidents((prev) => acknowledge(prev, id)),
    [],
  );

  return { incidents, history, receive, resolve, acknowledge: acknowledgeIncident };
}
