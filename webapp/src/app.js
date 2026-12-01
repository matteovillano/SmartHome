"use strict";

// Minimal Smart Home Brain web app: logs in to the broker over MQTT/WebSockets
// and shows the board status (home/system/status, see README "MQTT topics").

const STATUS_TOPIC = "home/system/status";
const STATE_FILTER = "home/+/+/state";
// home/room<R>/<kind><N>/state, see README "MQTT topics".
const STATE_TOPIC_RE = /^home\/room(\d+)\/(light|shutter|relay|traffic|rgb)(\d+)\/state$/;
const HEX_COLOR_RE = /^#[0-9a-f]{6}$/i;
const KIND_LABEL = { light: "Light", shutter: "Shutter", relay: "Relay", traffic: "Traffic light", rgb: "RGB light" };
const TRAFFIC_LAMPS = [
  { bit: 1, key: "red", short: "R", name: "Red" },
  { bit: 2, key: "yellow", short: "Y", name: "Yellow" },
  { bit: 4, key: "green", short: "G", name: "Green" },
];
const RGB_PRESETS = [
  { hex: "#ff0000", name: "Red" },
  { hex: "#00ff00", name: "Green" },
  { hex: "#0000ff", name: "Blue" },
  { hex: "#ffffff", name: "White" },
];
const COMMAND_TIMEOUT_MS = 3000;
const PREFS_KEY = "shb.login";  // URL and username only; the password is never stored

const $ = (id) => document.getElementById(id);

let client = null;
let lastStatus = null;      // last parsed status payload
let lastStatusAt = 0;       // Date.now() when it arrived
let everConnected = false; // distinguishes "wrong URL" from a later network drop

// Devices are discovered from the board's retained state topics, so the page
// needs no copy of config.h. Key: "room1/light1".
const devices = new Map(); // key -> { room, kind, id, value, pendingSince }

function loadPrefs() {
  try {
    return JSON.parse(localStorage.getItem(PREFS_KEY)) || {};
  } catch {
    return {};
  }
}

function savePrefs(prefs) {
  try {
    localStorage.setItem(PREFS_KEY, JSON.stringify(prefs));
  } catch {
    // Storage blocked (private mode): the form just starts empty next time.
  }
}

function setConn(text, kind) {
  const el = $("conn");
  el.textContent = text;
  el.className = `pill pill-${kind}`;
}

function showLoginError(message) {
  const el = $("login-error");
  el.textContent = message;
  el.hidden = !message;
}

function formatUptime(totalSeconds) {
  const s = Math.max(0, Math.floor(totalSeconds));
  const d = Math.floor(s / 86400);
  const h = Math.floor((s % 86400) / 3600);
  const m = Math.floor((s % 3600) / 60);
  const parts = [];
  if (d) parts.push(`${d}d`);
  if (d || h) parts.push(`${h}h`);
  parts.push(`${m}m`, `${s % 60}s`);
  return parts.join(" ");
}

function renderStatus() {
  const state = $("board-state");
  if (!lastStatus) {
    state.textContent = "Waiting for status…";
    state.className = "board board-unknown";
    return;
  }

  const online = lastStatus.online === true;
  state.textContent = online ? "Board online" : "Board offline";
  state.className = `board board-${online ? "online" : "offline"}`;

  // The board publishes uptime only at the moment of sending (NFR5: no periodic
  // stream), so the page extrapolates it while the board is online.
  if (online && Number.isFinite(lastStatus.uptime_s)) {
    $("uptime").textContent = formatUptime(lastStatus.uptime_s + (Date.now() - lastStatusAt) / 1000);
  } else {
    $("uptime").textContent = "–";
  }
  $("errors").textContent = Number.isFinite(lastStatus.errors) ? String(lastStatus.errors) : "–";
  $("fw").textContent = typeof lastStatus.fw === "string" ? lastStatus.fw : "–";
  $("last-update").textContent = new Date(lastStatusAt).toLocaleTimeString();

  const lastError = $("last-error");
  lastError.textContent = lastStatus.last_error ? `Last error: ${lastStatus.last_error}` : "";
  lastError.hidden = !lastStatus.last_error;
}

function boardOnline() {
  return Boolean(client && lastStatus && lastStatus.online === true);
}

function formatTrafficMask(mask) {
  const active = TRAFFIC_LAMPS.filter((l) => (mask & l.bit) !== 0).map((l) => l.name);
  return active.length > 0 ? active.join(" + ") : "Off";
}

function formatDeviceState(d) {
  if (d.pendingSince) return "Sending…";
  if (d.kind === "shutter") return `${d.value}% open`;
  if (d.kind === "traffic") return formatTrafficMask(d.value);
  if (d.kind === "rgb") return d.value === "#000000" ? "Off" : d.value.toUpperCase();
  return d.value > 0 ? "On" : "Off";
}

function renderRooms() {
  const list = $("room-list");
  $("rooms-empty").hidden = devices.size > 0;
  list.replaceChildren();

  const rooms = new Map();
  for (const d of [...devices.values()].sort((a, b) => a.room - b.room || a.kind.localeCompare(b.kind) || a.id - b.id)) {
    if (!rooms.has(d.room)) rooms.set(d.room, []);
    rooms.get(d.room).push(d);
  }

  for (const [room, roomDevices] of rooms) {
    const card = document.createElement("div");
    card.className = "room";
    const title = document.createElement("h3");
    title.textContent = `Room ${room}`;
    card.append(title);

    for (const d of roomDevices) {
      const row = document.createElement("div");
      row.className = "device";

      const name = document.createElement("div");
      name.className = "device-name";
      const label = document.createElement("span");
      label.textContent = `${KIND_LABEL[d.kind]} ${d.id}`;
      const state = document.createElement("span");
      state.className = "device-state";
      state.textContent = formatDeviceState(d);
      name.append(label, state);
      row.append(name);

      if (d.kind === "traffic") {
        const controls = document.createElement("div");
        controls.className = "traffic-controls" + (d.pendingSince ? " pending" : "");
        for (const lamp of TRAFFIC_LAMPS) {
          const on = (d.value & lamp.bit) !== 0;
          const btn = document.createElement("button");
          btn.type = "button";
          btn.className = `lamp lamp-${lamp.key}`;
          btn.textContent = lamp.short;
          btn.setAttribute("aria-pressed", String(on));
          btn.setAttribute("aria-label", `${KIND_LABEL[d.kind]} ${d.id} ${lamp.name}, room ${room}`);
          btn.disabled = !boardOnline();
          btn.title = btn.disabled ? "Board offline" : `Toggle ${lamp.name}`;
          btn.addEventListener("click", () => sendSet(d, d.value ^ lamp.bit));
          controls.append(btn);
        }
        const offBtn = document.createElement("button");
        offBtn.type = "button";
        offBtn.className = "secondary lamp-off";
        offBtn.textContent = "Off";
        offBtn.disabled = !boardOnline() || d.value === 0;
        offBtn.title = !boardOnline() ? "Board offline" : "Turn all LEDs off";
        offBtn.addEventListener("click", () => sendSet(d, 0));
        controls.append(offBtn);
        row.append(controls);
      } else if (d.kind === "rgb") {
        const controls = document.createElement("div");
        controls.className = "rgb-controls" + (d.pendingSince ? " pending" : "");

        const picker = document.createElement("input");
        picker.type = "color";
        picker.className = "color-picker";
        picker.value = HEX_COLOR_RE.test(d.value) ? d.value : "#000000";
        picker.disabled = !boardOnline();
        picker.setAttribute("aria-label", `${KIND_LABEL[d.kind]} ${d.id} color, room ${room}`);
        picker.title = picker.disabled ? "Board offline" : "Pick RGB color";
        // Use "change" (not "input") so dragging the color wheel does not flood MQTT (NFR5).
        picker.addEventListener("change", () => sendSet(d, picker.value.toLowerCase()));
        controls.append(picker);

        for (const preset of RGB_PRESETS) {
          const swatch = document.createElement("button");
          swatch.type = "button";
          swatch.className = "swatch";
          swatch.style.background = preset.hex;
          swatch.setAttribute("aria-pressed", String(d.value === preset.hex));
          swatch.setAttribute("aria-label", `${KIND_LABEL[d.kind]} ${d.id} ${preset.name}, room ${room}`);
          swatch.disabled = !boardOnline();
          swatch.title = swatch.disabled ? "Board offline" : preset.name;
          swatch.addEventListener("click", () => sendSet(d, preset.hex));
          controls.append(swatch);
        }

        const offBtn = document.createElement("button");
        offBtn.type = "button";
        offBtn.className = "secondary lamp-off";
        offBtn.textContent = "Off";
        offBtn.disabled = !boardOnline() || d.value === "#000000";
        offBtn.title = !boardOnline() ? "Board offline" : "Turn RGB LED off";
        offBtn.addEventListener("click", () => sendSet(d, "#000000"));
        controls.append(offBtn);
        row.append(controls);
      } else if (d.kind !== "shutter") {
        // Lights and relay are on/off for now; shutters get a slider later.
        const sw = document.createElement("button");
        sw.type = "button";
        sw.className = "switch" + (d.pendingSince ? " pending" : "");
        sw.setAttribute("role", "switch");
        sw.setAttribute("aria-checked", String(d.value > 0));
        sw.setAttribute("aria-label", `${KIND_LABEL[d.kind]} ${d.id}, room ${room}`);
        sw.disabled = !boardOnline();
        sw.title = sw.disabled ? "Board offline" : "";
        sw.addEventListener("click", () => sendSet(d, d.value > 0 ? 0 : 100));
        row.append(sw);
      }
      card.append(row);
    }
    list.append(card);
  }
}

function sendSet(device, value) {
  if (!boardOnline()) return;
  const topic = `home/room${device.room}/${device.kind}${device.id}/set`;
  device.pendingSince = performance.now();
  renderRooms();
  // Not retained: a stale command must never be replayed to the board later.
  client.publish(topic, String(value), { qos: 1, retain: false });
}

function onStateMessage(topic, payload) {
  const m = STATE_TOPIC_RE.exec(topic);
  if (!m) return;
  const [, room, kind, id] = m;
  const raw = payload.toString().trim();
  let value;
  if (kind === "rgb") {
    if (!HEX_COLOR_RE.test(raw)) return;
    value = raw.toLowerCase();
  } else {
    value = Number.parseInt(raw, 10);
    if (!Number.isFinite(value)) return;
  }
  const key = `room${room}/${kind}${id}`;
  const device = devices.get(key) || { room: Number(room), kind, id: Number(id), pendingSince: 0 };
  if (device.pendingSince) {
    // Web -> broker -> M7 -> M4 -> state back to the web (NFR2 target: <= 500 ms).
    const ms = Math.round(performance.now() - device.pendingSince);
    $("latency").textContent = `Last command confirmed in ${ms} ms.`;
    device.pendingSince = 0;
  }
  device.value = value;
  devices.set(key, device);
  renderRooms();
}

function onStatusMessage(payload) {
  try {
    const parsed = JSON.parse(payload.toString());
    if (typeof parsed !== "object" || parsed === null) throw new Error("not an object");
    lastStatus = parsed;
    lastStatusAt = Date.now();
  } catch (err) {
    console.warn("Ignoring malformed status payload:", payload.toString(), err);
    return;
  }
  renderStatus();
  renderRooms(); // switches follow the board's online state
}

function showDashboard(visible) {
  $("login").hidden = visible;
  $("dashboard").hidden = !visible;
  $("rooms").hidden = !visible;
}

function connect(url, username, password) {
  const button = $("login-form").querySelector("button");
  button.disabled = true;
  showLoginError("");
  setConn("Connecting…", "off");

  client = mqtt.connect(url, {
    username,
    password,
    clientId: `shb-web-${Math.random().toString(16).slice(2, 10)}`,
    reconnectPeriod: 3000,
    connectTimeout: 8000,
    clean: true,
  });

  client.on("connect", () => {
    everConnected = true;
    button.disabled = false;
    setConn("Connected", "on");
    showDashboard(true);
    client.subscribe([STATUS_TOPIC, STATE_FILTER], { qos: 1 }, (err) => {
      if (err) console.error("Subscribe failed:", err);
    });
  });

  client.on("message", (topic, payload) => {
    if (topic === STATUS_TOPIC) onStatusMessage(payload);
    else onStateMessage(topic, payload);
  });

  client.on("reconnect", () => setConn("Reconnecting…", "off"));
  client.on("offline", () => setConn("Broker unreachable", "bad"));

  client.on("close", () => {
    // Never connected: the URL is wrong or the broker is down. Stop retrying.
    // After a successful connection, keep retrying (the page recovers by itself).
    if (!everConnected && client) {
      disconnect();
      showLoginError(`Cannot reach the broker at ${url}.`);
    }
  });

  client.on("error", (err) => {
    // Wrong credentials are final: stop retrying and go back to the login form.
    const authFailed = err && (err.code === 4 || err.code === 5 || /not authori[sz]ed|bad user/i.test(err.message));
    if (authFailed) {
      disconnect();
      showLoginError("Login refused: check username and password.");
    }
  });
}

function disconnect() {
  everConnected = false;
  if (client) {
    // Clear the reference first: end() can emit "close" synchronously.
    const old = client;
    client = null;
    old.end(true);
  }
  lastStatus = null;
  devices.clear();
  $("latency").textContent = "";
  renderStatus();
  renderRooms();
  showDashboard(false);
  setConn("Disconnected", "off");
  $("login-form").querySelector("button").disabled = false;
}

function init() {
  const prefs = loadPrefs();
  // Default: broker on the same host that serves this page (see broker/mosquitto.conf).
  $("url").value = prefs.url || `ws://${location.hostname || "localhost"}:9001`;
  $("username").value = prefs.username || "";

  $("login-form").addEventListener("submit", (event) => {
    event.preventDefault();
    const url = $("url").value.trim();
    const username = $("username").value.trim();
    savePrefs({ url, username });
    connect(url, username, $("password").value);
    $("password").value = "";
  });

  $("disconnect").addEventListener("click", disconnect);

  setInterval(() => {
    if (lastStatus && lastStatus.online === true) renderStatus();

    // A command without confirmation is shown as failed instead of pending forever.
    let expired = false;
    for (const d of devices.values()) {
      if (d.pendingSince && performance.now() - d.pendingSince > COMMAND_TIMEOUT_MS) {
        d.pendingSince = 0;
        expired = true;
      }
    }
    if (expired) {
      $("latency").textContent = "No confirmation from the board: the command may not have been executed.";
      renderRooms();
    }
  }, 1000);
}

init();
