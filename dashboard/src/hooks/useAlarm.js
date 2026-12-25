import { useCallback, useEffect, useRef, useState } from "react";
import { prefersReducedMotion } from "../lib/config.js";
import { shownIncidentLabel } from "../lib/presentation.js";

const TONES_HZ = [880, 660, 880];
const TONE_SPACING_S = 0.32;
const TONE_LENGTH_S = 0.24;
const TONE_ATTACK_S = 0.03;
const PATTERN_LENGTH_S = 1.8;
const PEAK_GAIN = 0.18;
const FLOOR_GAIN = 0.0001;

// The siren is one looping buffer rather than tones on a timer: browsers slow timers in a
// hidden tab to as little as once a minute, but the audio thread keeps looping.
const renderPattern = (context) => {
  const rate = context.sampleRate;
  const buffer = context.createBuffer(1, Math.ceil(PATTERN_LENGTH_S * rate), rate);
  const samples = buffer.getChannelData(0);
  TONES_HZ.forEach((frequency, tone) => {
    const start = Math.round(tone * TONE_SPACING_S * rate);
    for (let i = 0; i < TONE_LENGTH_S * rate; i++) {
      const t = i / rate;
      const ramp =
        t < TONE_ATTACK_S
          ? t / TONE_ATTACK_S
          : 1 - (t - TONE_ATTACK_S) / (TONE_LENGTH_S - TONE_ATTACK_S);
      const gain = FLOOR_GAIN * (PEAK_GAIN / FLOOR_GAIN) ** ramp;
      samples[start + i] = gain * (2 * ((t * frequency) % 1) - 1);
    }
  });
  return buffer;
};

// Sounds for as long as `active` is true. `blocked` says the browser is refusing to play
// sound; any click or key press fixes that, and `test` proves it.
export function useSiren(active) {
  const contextRef = useRef(null);
  const patternRef = useRef(null);
  const [blocked, setBlocked] = useState(false);

  // Safe to call at any time. The ref guard keeps StrictMode's double mount from leaving a
  // second context behind.
  const arm = useCallback(() => {
    const AudioCtx = window.AudioContext || window.webkitAudioContext;
    if (!AudioCtx) {
      setBlocked(true);
      return null;
    }
    if (contextRef.current === null) {
      const created = new AudioCtx();
      created.onstatechange = () => setBlocked(created.state !== "running");
      contextRef.current = created;
      patternRef.current = renderPattern(created);
    }
    const context = contextRef.current;
    // Without a gesture Chrome leaves this promise pending instead of rejecting it, so the
    // state decides `blocked`, not the promise.
    if (context.state !== "running") context.resume().catch(() => {});
    return context;
  }, []);

  const play = useCallback(
    (loop) => {
      const context = arm();
      if (!context) return null;
      const source = context.createBufferSource();
      source.buffer = patternRef.current;
      source.loop = loop;
      source.connect(context.destination);
      source.start();
      return source;
    },
    [arm],
  );

  useEffect(() => {
    arm();
    // A context that is merely slow to start should not flash the warning.
    const check = setTimeout(() => {
      if (contextRef.current?.state !== "running") setBlocked(true);
    }, 600);
    // Kept for the life of the page: iOS suspends audio again after a call or a screen lock.
    const events = ["pointerdown", "pointerup", "keydown"];
    const options = { passive: true, capture: true };
    events.forEach((name) => window.addEventListener(name, arm, options));
    return () => {
      clearTimeout(check);
      events.forEach((name) => window.removeEventListener(name, arm, options));
    };
  }, [arm]);

  useEffect(() => {
    if (!active) return undefined;
    // If the browser is still blocking sound, the source waits in the suspended context and
    // starts with the first gesture.
    const source = play(true);
    return () => source?.stop();
  }, [active, play]);

  const test = useCallback(() => play(false), [play]);
  return { blocked, test };
}

const supportsNotifications = () => typeof Notification !== "undefined";

// Asks once on load, which works when the browser already trusts the page, and again on the
// first interaction, because Firefox and Safari only accept the request inside a gesture.
export function useNotificationPermission() {
  useEffect(() => {
    const request = () => {
      if (!supportsNotifications() || Notification.permission !== "default") return;
      Notification.requestPermission()?.catch(() => {});
    };
    request();
    const options = { once: true, passive: true, capture: true };
    window.addEventListener("pointerup", request, options);
    window.addEventListener("keydown", request, options);
    return () => {
      window.removeEventListener("pointerup", request, options);
      window.removeEventListener("keydown", request, options);
    };
  }, []);
}

export const notifyIncident = (incident, onOpen) => {
  if (!supportsNotifications() || Notification.permission !== "granted" || !document.hidden) return;
  try {
    const notification = new Notification(shownIncidentLabel(incident.event), {
      body: `${incident.deviceId} at ${incident.lat.toFixed(5)}, ${incident.lng.toFixed(5)}`,
      // One notification per device instead of a stack, but each new alert announces itself.
      tag: incident.deviceId,
      renotify: true,
      // The operator is elsewhere when this fires, so it must not dismiss itself.
      requireInteraction: true,
    });
    notification.onclick = () => {
      window.focus();
      onOpen();
      notification.close();
    };
  } catch (err) {
    console.warn("[ResQPack] Could not raise notification:", err);
  }
};

const BASE_TITLE = "ResQPack";

// The tab title is the one cue that survives a background tab with sound blocked.
export function useTitleAlert(deviceId) {
  useEffect(() => {
    if (!deviceId) return undefined;
    const label = `ALERT: ${deviceId.slice(0, 32)}`;
    document.title = label;
    // Reduced motion asks for no flicker, so the title states the alarm and holds still.
    const flash = prefersReducedMotion()
      ? null
      : setInterval(() => {
          document.title = document.title === label ? BASE_TITLE : label;
        }, 1000);
    return () => {
      clearInterval(flash);
      document.title = BASE_TITLE;
    };
  }, [deviceId]);
}
