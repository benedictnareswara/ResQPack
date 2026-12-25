import { useCallback, useEffect, useRef, useState } from "react";
import mqtt from "mqtt";
import { MQTT_TOPIC_FILTERS, brokerUrlsFor } from "../lib/config.js";
import { MAX_PAYLOAD_BYTES } from "../lib/packets.js";

const RECONNECT_MS = 1000;
const RECONNECT_MAX_MS = 10000;
const SUBSCRIBE_TIMEOUT_MS = 8000;

const BROKER_URLS = brokerUrlsFor(window.location.protocol);

// Calls onMessage(raw, topic, retained) for every message. state is "connecting" until the
// first attempt fails, "connected" once the subscription is confirmed, else "disconnected".
export function useMqtt(onMessage) {
  const [state, setState] = useState("connecting");
  const [brokerUrl, setBrokerUrl] = useState(BROKER_URLS[0] || "");
  const clientRef = useRef(null);

  // The connection effect runs once and would keep the first render's handler forever.
  const handlerRef = useRef(onMessage);
  useEffect(() => {
    handlerRef.current = onMessage;
  }, [onMessage]);

  useEffect(() => {
    let stopped = false;
    let reconnectTimer = null;
    let failures = 0;
    // One ID for the life of the page, with a persistent session and QoS 1: a crash published
    // while this page was reconnecting is then delivered live afterwards. If the session is
    // lost, only the last event of each vest comes back, as a retained replay, and it alarms
    // only if its trigger time shows that it is recent.
    const clientId = `resqpack-web-${Math.random().toString(16).slice(2, 12)}`;
    const subscribedBrokers = new Set();

    const connect = (index) => {
      if (stopped || BROKER_URLS.length === 0) return;
      const url = BROKER_URLS[index % BROKER_URLS.length];
      let opened = false;
      let retryScheduled = false;
      // Brokers replay retained messages only in answer to a SUBSCRIBE. On a resumed session
      // everything is a queued live message, even from brokers that leave the flag set.
      let subscribed = false;
      setBrokerUrl(url);

      const client = mqtt.connect(url, {
        clientId,
        clean: false,
        connectTimeout: 4000,
        reconnectPeriod: 0,
        keepalive: 30,
        protocolVersion: 4,
      });
      clientRef.current = client;

      const retry = (nextIndex) => {
        if (stopped || retryScheduled) return;
        retryScheduled = true;
        setState("disconnected");
        client.end(true);
        const delay = Math.min(RECONNECT_MS * 2 ** failures, RECONNECT_MAX_MS);
        failures += 1;
        reconnectTimer = window.setTimeout(() => connect(nextIndex), delay);
      };
      const ready = () => {
        opened = true;
        failures = 0;
        setState("connected");
      };

      client.on("connect", (connack) => {
        if (connack.sessionPresent && subscribedBrokers.has(url)) {
          ready();
          return;
        }
        subscribed = true;
        // A broker that accepts the connection but never confirms the subscription would leave
        // this page deaf, with nothing on the socket to report it.
        const timeout = window.setTimeout(() => {
          console.warn(`[ResQPack] ${url} did not confirm the subscription`);
          retry(index + 1);
        }, SUBSCRIBE_TIMEOUT_MS);
        client.subscribe(MQTT_TOPIC_FILTERS, { qos: 1 }, (err) => {
          window.clearTimeout(timeout);
          if (stopped || retryScheduled) return;
          if (err) {
            console.warn("[ResQPack] MQTT subscribe failed:", err);
            retry(index + 1);
            return;
          }
          subscribedBrokers.add(url);
          ready();
        });
      });

      client.on("message", (topic, payload, packet) => {
        if (stopped || payload.length > MAX_PAYLOAD_BYTES) return;
        try {
          handlerRef.current(payload.toString(), topic, subscribed && packet.retain === true);
        } catch (err) {
          // One bad message must not take the connection, and every later alert, down with it.
          console.error("[ResQPack] Could not handle message:", err);
        }
      });

      client.on("close", () => retry(opened ? index : index + 1));
      client.on("error", (err) => {
        console.warn(`[ResQPack] MQTT error on ${url}:`, err.message);
        if (!opened) retry(index + 1);
      });
    };

    connect(0);

    return () => {
      stopped = true;
      window.clearTimeout(reconnectTimer);
      clientRef.current?.end(true);
      clientRef.current = null;
    };
  }, []);

  // Never retained: a retained simulation would stay on the topic for every later dashboard.
  const publish = useCallback(
    (topic, payload) => clientRef.current?.publish(topic, payload, { qos: 1, retain: false }),
    [],
  );

  return { state, brokerUrl, publish };
}
