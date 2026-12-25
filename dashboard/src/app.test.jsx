// @vitest-environment jsdom
import { Buffer } from "node:buffer";
import { EventEmitter } from "node:events";
import { StrictMode, act } from "react";
import { createRoot } from "react-dom/client";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import mqtt from "mqtt";
import App from "./app.jsx";

// The whole alert path, from a broker message to the siren. Only the edges are fake: the MQTT
// client, the audio context, and the map, which needs a real layout.
vi.mock("mqtt", () => ({ default: { connect: vi.fn() } }));
vi.mock("./hooks/useIncidentMap.js", () => ({
  useIncidentMap: () => ({
    containerRef: { current: null },
    flyTo: () => {},
    focusAlert: () => {},
    showHistoryEntry: () => {},
    fitAll: () => {},
  }),
}));

const MINUTE = 60_000;
const HOUR = 60 * MINUTE;
const TOPIC = "resqpack/v1/devices/vest/events";

let clients;
let sessionPresent;
let confirmsSubscriptions;
class FakeClient extends EventEmitter {
  constructor(url, options) {
    super();
    Object.assign(this, { url, options });
    this.end = vi.fn();
    this.publish = vi.fn();
    this.subscribe = vi.fn((_topics, _options, done) => {
      if (confirmsSubscriptions) done(null);
    });
  }
}

let sources;
class FakeAudioContext {
  state = "running";
  sampleRate = 8000;
  destination = {};
  createBuffer(_channels, length) {
    const samples = new Float32Array(length);
    return { getChannelData: () => samples };
  }
  createBufferSource() {
    const source = { loop: false, playing: false, connect() {} };
    source.start = () => (source.playing = true);
    source.stop = () => (source.playing = false);
    sources.push(source);
    return source;
  }
}
const sirens = () => sources.filter((source) => source.playing && source.loop).length;

let root;
const openPage = () => {
  root = createRoot(document.body.appendChild(document.createElement("div")));
  act(() =>
    root.render(
      <StrictMode>
        <App />
      </StrictMode>,
    ),
  );
  connect();
};
const closePage = () => {
  act(() => root?.unmount());
  root = null;
  document.body.replaceChildren();
};
const reload = () => {
  closePage();
  openPage();
};

const connect = () => act(() => clients.at(-1).emit("connect", { sessionPresent }));
const wait = (ms) => act(() => vi.advanceTimersByTime(ms));
const deliver = (over = {}, retain = false) => {
  const event = {
    device: "vest",
    seq: 0x10001,
    event: "CRASH_CONFIRMED",
    valid: 1,
    lat: -6.2,
    lon: 106.8,
    ts_ms: Date.now(),
    received_ms: 60_000,
    age_ms: 300,
    accel_g: 4.1,
    ...over,
  };
  act(() => clients.at(-1).emit("message", TOPIC, Buffer.from(JSON.stringify(event)), { retain }));
};
const button = (name) =>
  [...document.querySelectorAll("button")].find((element) =>
    (element.getAttribute("aria-label") ?? element.textContent).startsWith(name),
  );
const click = (name) => act(() => button(name).click());
const cards = () => document.querySelectorAll(".incident-card").length;
const toasts = () => document.querySelectorAll(".toast").length;

beforeEach(() => {
  vi.useFakeTimers({ now: 1_790_000_000_000 });
  vi.stubGlobal("IS_REACT_ACT_ENVIRONMENT", true);
  vi.stubGlobal("AudioContext", FakeAudioContext);
  vi.spyOn(console, "warn").mockImplementation(() => {});
  localStorage.clear();
  sources = [];
  clients = [];
  sessionPresent = false;
  confirmsSubscriptions = true;
  mqtt.connect.mockImplementation((url, options) => {
    clients.push(new FakeClient(url, options));
    return clients.at(-1);
  });
});
afterEach(() => {
  closePage();
  vi.useRealTimers();
  vi.unstubAllGlobals();
  vi.restoreAllMocks();
});

describe("a live crash", () => {
  beforeEach(openPage);

  it("sounds one siren and is announced", () => {
    expect(sirens()).toBe(0);
    deliver();
    expect(sirens()).toBe(1);
    expect(cards()).toBe(1);
    expect(toasts()).toBe(1);
    expect(document.querySelector("[role=alert]").textContent).toMatch(/vest/);
    expect(document.title).toMatch(/ALERT: vest/);
  });

  it("is silenced by acknowledging it, and stays silent after a reload", () => {
    deliver();
    click("Acknowledge");
    expect(sirens()).toBe(0);
    reload();
    expect(sirens()).toBe(0);
    expect(cards()).toBe(1);
  });

  it("stays silent while muted and sounds again once unmuted", () => {
    click("Mute alert sound");
    deliver();
    expect(sirens()).toBe(0);
    expect(cards()).toBe(1);
    click("Unmute alert sound");
    expect(sirens()).toBe(1);
  });

  it("sounds again for the next crash after the first was acknowledged", () => {
    deliver();
    click("Acknowledge");
    deliver({ seq: 0x10002 });
    expect(sirens()).toBe(1);
  });

  it("does not sound again for a resend", () => {
    deliver({ ts_ms: 0 });
    click("Acknowledge");
    wait(3 * HOUR);
    deliver({ ts_ms: 0, received_ms: 5 });
    wait(4 * HOUR);
    reload();
    deliver({ ts_ms: 0, received_ms: 6 });
    expect(sirens()).toBe(0);
    expect(cards()).toBe(1);
  });

  it("keeps sounding after a reload until someone acknowledges it", () => {
    deliver();
    reload();
    expect(sirens()).toBe(1);
    expect(document.querySelector(".right-panel").textContent).toContain("Resolve incident");
    deliver({}, true);
    expect(cards()).toBe(1);
    click("Acknowledge");
    expect(sirens()).toBe(0);
  });

  it("stays closed after a reload once it was resolved", () => {
    deliver();
    click("Resolve incident");
    reload();
    deliver({}, true);
    expect(sirens()).toBe(0);
    expect(cards()).toBe(0);
  });
});

describe("a replayed crash", () => {
  beforeEach(openPage);

  it("is listed silently when it is old", () => {
    deliver({ ts_ms: Date.now() - HOUR }, true);
    expect(sirens()).toBe(0);
    expect(toasts()).toBe(0);
    expect(cards()).toBe(1);
  });

  it("alarms when it is recent", () => {
    deliver({ ts_ms: Date.now() - 5 * MINUTE }, true);
    expect(sirens()).toBe(1);
    expect(toasts()).toBe(1);
  });

  it("alarms when it happened during an outage that also lost the session", () => {
    act(() => clients.at(-1).emit("close"));
    wait(2 * HOUR);
    connect();
    deliver({ ts_ms: Date.now() - HOUR }, true);
    expect(sirens()).toBe(1);
  });
});

it("does not alarm for history written by the original dashboard", () => {
  const entry = {
    id: 1,
    key: "vest:0",
    deviceId: "vest",
    lat: -6.2,
    lng: 106.8,
    timestamp: new Date(Date.now() - MINUTE).toISOString(),
    status: "CRASH_CONFIRMED",
  };
  localStorage.setItem("resqpack:history:v1", JSON.stringify([entry]));
  openPage();
  expect(sirens()).toBe(0);
});

describe("the broker connection", () => {
  it("asks for a session that outlives the socket, at QoS 1", () => {
    openPage();
    const client = clients.at(-1);
    expect(client.options.clean).toBe(false);
    expect(client.subscribe.mock.calls[0][1]).toEqual({ qos: 1 });
    act(() => client.emit("close"));
    wait(1000);
    expect(clients.at(-1)).not.toBe(client);
    expect(clients.at(-1).options.clientId).toBe(client.options.clientId);
  });

  it("treats everything on a resumed session as live", () => {
    openPage();
    act(() => clients.at(-1).emit("close"));
    wait(1000);
    sessionPresent = true;
    connect();
    deliver({ ts_ms: 0 }, true);
    expect(sirens()).toBe(1);
  });

  it("tries again when the subscription is never confirmed", () => {
    confirmsSubscriptions = false;
    openPage();
    const client = clients.at(-1);
    wait(8000);
    expect(document.body.textContent).toContain("Offline");
    expect(client.end).toHaveBeenCalled();
    wait(1000);
    expect(clients.at(-1)).not.toBe(client);
    confirmsSubscriptions = true;
    connect();
    expect(document.body.textContent).toContain("Connected");
    const last = clients.at(-1);
    wait(MINUTE);
    expect(clients.at(-1)).toBe(last);
  });
});
