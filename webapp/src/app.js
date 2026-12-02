"use strict";

// Minimal Smart Home Brain web app: logs in to the broker over MQTT/WebSockets
// and shows the board status (home/system/status, see README "MQTT topics").

const STATUS_TOPIC = "home/system/status";
const ROUTINES_TOPIC = "home/system/routines";
const RULES_TOPIC = "home/system/rules";
const STATE_FILTER = "home/+/+/state";
const SENSOR_FILTER = "home/+/sensor/+";
// home/room<R>/<kind><N>/state, see README "MQTT topics".
const STATE_TOPIC_RE = /^home\/room(\d+)\/(light|shutter|relay|traffic|rgb)(\d+)\/state$/;
const SENSOR_TOPIC_RE = /^home\/room(\d+)\/sensor\/(motion|light)$/;
const HEX_COLOR_RE = /^#[0-9a-f]{6}$/i;
const KIND_LABEL = { light: "Light", shutter: "Shutter", relay: "Relay", traffic: "Traffic light", rgb: "RGB light" };
const KIND_TO_ACTION = {
  light: "LIGHT_SET",
  shutter: "SHUTTER_SET",
  relay: "RELAY_SET",
  traffic: "TRAFFIC_SET",
  rgb: "RGB_SET",
};
const ACTION_TO_KIND = {
  LIGHT_SET: "light",
  SHUTTER_SET: "shutter",
  RELAY_SET: "relay",
  TRAFFIC_SET: "traffic",
  RGB_SET: "rgb",
};
const WEEKDAYS = [
  { key: "mon", label: "Mon" },
  { key: "tue", label: "Tue" },
  { key: "wed", label: "Wed" },
  { key: "thu", label: "Thu" },
  { key: "fri", label: "Fri" },
  { key: "sat", label: "Sat" },
  { key: "sun", label: "Sun" },
];
const MAX_ROUTINES = 12;
const MAX_ROUTINE_ACTIONS = 16;
const ROUTINES_JSON_MAX_BYTES = 4096;
const MAX_RULES = 12;
const MAX_RULE_CONDITIONS = 4;
const RULES_JSON_MAX_BYTES = 4096;
const COMPARE_OPS = ["<", "<=", "==", "!=", ">=", ">"];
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
const sensors = new Map(); // room -> { motion?: number, light?: number }
let routines = [];         // array of routine objects synced via home/system/routines
let editingRoutineId = null;
let draftActions = [];
let draftDays = new Set();
let rules = [];            // array of rule objects synced via home/system/rules
let editingRuleId = null;
let draftRuleConditions = [];
let draftRuleActions = [];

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

  if (online && typeof lastStatus.rtc === "string" && lastStatus.rtc.length > 0) {
    $("rtc-clock").textContent = lastStatus.rtc;
  } else {
    $("rtc-clock").textContent = "–";
  }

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
  for (const room of sensors.keys()) {
    if (!rooms.has(room)) rooms.set(room, []);
  }
  $("rooms-empty").hidden = rooms.size > 0;

  for (const [room, roomDevices] of [...rooms.entries()].sort((a, b) => a[0] - b[0])) {
    const card = document.createElement("div");
    card.className = "room";
    const title = document.createElement("h3");
    title.textContent = `Room ${room}`;
    card.append(title);

    const roomSensors = sensors.get(room);
    if (roomSensors && (roomSensors.motion !== undefined || roomSensors.light !== undefined)) {
      const strip = document.createElement("div");
      strip.className = "sensors-strip";
      if (roomSensors.motion !== undefined) {
        const pill = document.createElement("span");
        pill.className = "sensor-pill" + (roomSensors.motion > 0 ? " active" : "");
        pill.textContent = roomSensors.motion > 0 ? "Motion: Detected" : "Motion: Clear";
        strip.append(pill);
      }
      if (roomSensors.light !== undefined) {
        const pill = document.createElement("span");
        pill.className = "sensor-pill";
        pill.textContent = `Light: ${roomSensors.light} lux`;
        strip.append(pill);
      }
      card.append(strip);
    }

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

function sortedDevices() {
  return [...devices.values()].sort((a, b) => a.room - b.room || a.kind.localeCompare(b.kind) || a.id - b.id);
}

function showRoutineError(message) {
  const el = $("routine-error");
  el.textContent = message;
  el.hidden = !message;
}

function formatDays(days) {
  if (!Array.isArray(days) || days.length === 0 || days.length === 7) return "Every day";
  const set = new Set(days.map((d) => String(d).toLowerCase()));
  const weekdaysOnly = ["mon", "tue", "wed", "thu", "fri"].every((d) => set.has(d)) && set.size === 5;
  if (weekdaysOnly) return "Mon–Fri";
  const weekendOnly = ["sat", "sun"].every((d) => set.has(d)) && set.size === 2;
  if (weekendOnly) return "Sat–Sun";
  return WEEKDAYS.filter((d) => set.has(d.key)).map((d) => d.label).join(", ");
}

function formatActionSummary(action) {
  const kind = ACTION_TO_KIND[action.type];
  const label = kind ? `${KIND_LABEL[kind]} ${action.device}` : `${action.type} ${action.device}`;
  if (action.type === "RGB_SET") {
    const hex = typeof action.value === "string" ? action.value.toUpperCase() : `#${Number(action.value).toString(16).padStart(6, "0").toUpperCase()}`;
    return `${label} → ${hex === "#000000" ? "Off" : hex}`;
  }
  if (action.type === "TRAFFIC_SET") {
    return `${label} → ${formatTrafficMask(Number(action.value))}`;
  }
  if (action.type === "SHUTTER_SET") {
    return `${label} → ${action.value}%`;
  }
  return `${label} → ${Number(action.value) > 0 ? "On" : "Off"}`;
}

function publishRoutines(nextList) {
  if (!client) return false;
  const json = JSON.stringify(nextList);
  if (new TextEncoder().encode(json).length >= ROUTINES_JSON_MAX_BYTES) {
    showRoutineError("Too many routines or long names (max 4 KB JSON).");
    return false;
  }
  routines = nextList;
  renderRoutines();
  // Retained so the board gets the latest list on reconnect and other browsers stay in sync.
  client.publish(ROUTINES_TOPIC, json, { qos: 1, retain: true });
  return true;
}

function onRoutinesMessage(payload) {
  try {
    const parsed = JSON.parse(payload.toString());
    if (!Array.isArray(parsed)) throw new Error("not an array");
    routines = parsed;
  } catch (err) {
    console.warn("Ignoring malformed routines payload:", payload.toString(), err);
    return;
  }
  renderRoutines();
}

function renderRoutines() {
  const list = $("routine-list");
  $("routines-empty").hidden = routines.length > 0;
  $("routine-new").disabled = !client || routines.length >= MAX_ROUTINES;
  list.replaceChildren();

  for (const r of routines) {
    const item = document.createElement("div");
    item.className = "routine-item" + (r.enabled ? "" : " disabled");

    const info = document.createElement("div");
    info.className = "routine-info";
    const title = document.createElement("div");
    title.className = "routine-title";
    title.textContent = `${r.trigger?.at || "??:??"} · ${r.name || `Routine #${r.id}`}`;
    const meta = document.createElement("div");
    meta.className = "routine-meta";
    const actionsText = Array.isArray(r.actions) ? r.actions.map(formatActionSummary).join(" · ") : "";
    meta.textContent = `${formatDays(r.trigger?.days)} — ${actionsText}`;
    info.append(title, meta);

    const controls = document.createElement("div");
    controls.className = "routine-controls";

    const sw = document.createElement("button");
    sw.type = "button";
    sw.className = "switch";
    sw.setAttribute("role", "switch");
    sw.setAttribute("aria-checked", String(Boolean(r.enabled)));
    sw.setAttribute("aria-label", `Enable ${r.name || `routine ${r.id}`}`);
    sw.disabled = !client;
    sw.addEventListener("click", () => {
      const updated = routines.map((item) => (item.id === r.id ? { ...item, enabled: !item.enabled } : item));
      publishRoutines(updated);
    });

    const editBtn = document.createElement("button");
    editBtn.type = "button";
    editBtn.className = "secondary small-btn";
    editBtn.textContent = "Edit";
    editBtn.disabled = !client;
    editBtn.addEventListener("click", () => openRoutineForm(r));

    const delBtn = document.createElement("button");
    delBtn.type = "button";
    delBtn.className = "secondary small-btn";
    delBtn.textContent = "Delete";
    delBtn.disabled = !client;
    delBtn.addEventListener("click", () => {
      publishRoutines(routines.filter((item) => item.id !== r.id));
    });

    controls.append(sw, editBtn, delBtn);
    item.append(info, controls);
    list.append(item);
  }
}

function renderDayChips() {
  const container = $("r-days");
  container.replaceChildren();
  for (const day of WEEKDAYS) {
    const btn = document.createElement("button");
    btn.type = "button";
    btn.className = "day-chip";
    btn.textContent = day.label;
    btn.setAttribute("aria-pressed", String(draftDays.has(day.key)));
    btn.addEventListener("click", () => {
      if (draftDays.has(day.key)) draftDays.delete(day.key);
      else draftDays.add(day.key);
      renderDayChips();
    });
    container.append(btn);
  }
}

function availableDeviceOptions() {
  const list = sortedDevices();
  if (list.length > 0) {
    return list.map((d) => ({
      type: KIND_TO_ACTION[d.kind],
      device: d.id,
      label: `Room ${d.room} — ${KIND_LABEL[d.kind]} ${d.id}`,
    }));
  }
  return [
    { type: "LIGHT_SET", device: 1, label: "Room 1 — Light 1" },
    { type: "LIGHT_SET", device: 2, label: "Room 1 — Light 2" },
    { type: "LIGHT_SET", device: 3, label: "Room 1 — Light 3" },
    { type: "TRAFFIC_SET", device: 1, label: "Room 1 — Traffic light 1" },
    { type: "RGB_SET", device: 1, label: "Room 1 — RGB light 1" },
  ];
}

function defaultActionValue(type) {
  if (type === "RGB_SET") return "#ff8000";
  if (type === "TRAFFIC_SET") return 4;
  return 100;
}

function renderActionsInto(container, addBtn, actionsList) {
  const options = availableDeviceOptions();
  const maxForDevices = Math.min(MAX_ROUTINE_ACTIONS, options.length);
  addBtn.disabled = actionsList.length >= maxForDevices;
  container.replaceChildren();

  actionsList.forEach((action, index) => {
    const row = document.createElement("div");
    row.className = "action-row";

    const otherUsed = new Set(
      actionsList.filter((_, i) => i !== index).map((a) => `${a.type}:${a.device}`)
    );

    const select = document.createElement("select");
    const currentKey = `${action.type}:${action.device}`;
    let hasCurrent = false;
    for (const opt of options) {
      const key = `${opt.type}:${opt.device}`;
      const el = document.createElement("option");
      el.value = key;
      el.textContent = otherUsed.has(key) ? `${opt.label} (already added)` : opt.label;
      el.disabled = otherUsed.has(key);
      if (key === currentKey) {
        el.selected = true;
        hasCurrent = true;
      }
      select.append(el);
    }
    if (!hasCurrent) {
      const el = document.createElement("option");
      el.value = currentKey;
      el.textContent = `${action.type} #${action.device}`;
      el.selected = true;
      select.append(el);
    }
    select.addEventListener("change", () => {
      const [type, devStr] = select.value.split(":");
      const prevType = action.type;
      action.type = type;
      action.device = Number(devStr);
      if (type !== prevType) action.value = defaultActionValue(type);
      renderActionsInto(container, addBtn, actionsList);
    });
    row.append(select);

    const valWrap = document.createElement("div");
    valWrap.className = "action-value";
    if (action.type === "RGB_SET") {
      const hex = HEX_COLOR_RE.test(String(action.value)) ? String(action.value).toLowerCase() : "#000000";
      const picker = document.createElement("input");
      picker.type = "color";
      picker.className = "color-picker";
      picker.value = hex;
      picker.addEventListener("input", () => {
        action.value = picker.value.toLowerCase();
      });
      const offBtn = document.createElement("button");
      offBtn.type = "button";
      offBtn.className = "secondary lamp-off";
      offBtn.textContent = "Off";
      offBtn.addEventListener("click", () => {
        action.value = "#000000";
        renderActionsInto(container, addBtn, actionsList);
      });
      valWrap.append(picker, offBtn);
    } else if (action.type === "TRAFFIC_SET") {
      const mask = Number(action.value) || 0;
      for (const lamp of TRAFFIC_LAMPS) {
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = `lamp lamp-${lamp.key}`;
        btn.textContent = lamp.short;
        btn.setAttribute("aria-pressed", String((mask & lamp.bit) !== 0));
        btn.addEventListener("click", () => {
          action.value = mask ^ lamp.bit;
          renderActionsInto(container, addBtn, actionsList);
        });
        valWrap.append(btn);
      }
    } else {
      const stateSel = document.createElement("select");
      for (const [val, label] of [[100, "On"], [0, "Off"]]) {
        const el = document.createElement("option");
        el.value = String(val);
        el.textContent = label;
        if ((Number(action.value) > 0 ? 100 : 0) === val) el.selected = true;
        stateSel.append(el);
      }
      stateSel.addEventListener("change", () => {
        action.value = Number(stateSel.value);
      });
      valWrap.append(stateSel);
    }
    row.append(valWrap);

    if (actionsList.length > 1) {
      const rmBtn = document.createElement("button");
      rmBtn.type = "button";
      rmBtn.className = "secondary small-btn action-remove";
      rmBtn.textContent = "×";
      rmBtn.title = "Remove action";
      rmBtn.addEventListener("click", () => {
        actionsList.splice(index, 1);
        renderActionsInto(container, addBtn, actionsList);
      });
      row.append(rmBtn);
    }
    container.append(row);
  });
}

function renderActionRows() {
  renderActionsInto($("r-actions"), $("r-add-action"), draftActions);
}

function defaultRoutineTime() {
  // Default to the next minute (using the board's RTC time if known) for fast testing.
  const rtcMatch = typeof lastStatus?.rtc === "string" && /^(\d{2}):(\d{2})/.exec(lastStatus.rtc);
  let totalMin;
  if (rtcMatch) {
    totalMin = (Number(rtcMatch[1]) * 60 + Number(rtcMatch[2]) + 1) % 1440;
  } else {
    const now = new Date(Date.now() + 60000);
    totalMin = now.getHours() * 60 + now.getMinutes();
  }
  const hh = String(Math.floor(totalMin / 60)).padStart(2, "0");
  const mm = String(totalMin % 60).padStart(2, "0");
  return `${hh}:${mm}`;
}

function openRoutineForm(existing = null) {
  showRoutineError("");
  editingRoutineId = existing ? existing.id : null;
  $("routine-form-title").textContent = existing ? `Edit routine #${existing.id}` : "New routine";
  $("r-name").value = existing ? existing.name || "" : "";
  $("r-time").value = existing ? existing.trigger?.at || defaultRoutineTime() : defaultRoutineTime();
  const days = existing?.trigger?.days?.length ? existing.trigger.days : WEEKDAYS.map((d) => d.key);
  draftDays = new Set(days.map((d) => String(d).toLowerCase()));
  if (existing && Array.isArray(existing.actions) && existing.actions.length > 0) {
    draftActions = existing.actions.map((a) => ({ type: a.type, device: a.device, value: a.value }));
  } else {
    const first = availableDeviceOptions()[0];
    draftActions = [{ type: first.type, device: first.device, value: defaultActionValue(first.type) }];
  }
  renderDayChips();
  renderActionRows();
  $("routine-form").hidden = false;
  $("r-name").focus();
}

function closeRoutineForm() {
  $("routine-form").hidden = true;
  editingRoutineId = null;
  showRoutineError("");
}

function showRuleError(message) {
  const el = $("rule-error");
  el.textContent = message;
  el.hidden = !message;
}

function formatTriggerSummary(trigger) {
  if (!trigger) return "?";
  const room = `Room ${trigger.room}`;
  if (trigger.event === "MOTION") {
    return trigger.value === 0 ? `Motion cleared (${room})` : `Motion detected (${room})`;
  }
  if (trigger.event === "LIGHT_LEVEL") return `Light changes (${room})`;
  if (trigger.event === "BUTTON") return trigger.room === 0 ? "Button (whole house)" : `Button (${room})`;
  return `${trigger.event} (${room})`;
}

function formatConditionSummary(c) {
  const unit = c.sensor === "light" ? " lux" : "";
  return `${c.sensor} R${c.room} ${c.op} ${c.value}${unit}`;
}

function publishRules(nextList) {
  if (!client) return false;
  const json = JSON.stringify(nextList);
  if (new TextEncoder().encode(json).length >= RULES_JSON_MAX_BYTES) {
    showRuleError("Too many rules or long names (max 4 KB JSON).");
    return false;
  }
  rules = nextList;
  renderRules();
  client.publish(RULES_TOPIC, json, { qos: 1, retain: true });
  return true;
}

function onRulesMessage(payload) {
  try {
    const parsed = JSON.parse(payload.toString());
    if (!Array.isArray(parsed)) throw new Error("not an array");
    rules = parsed;
  } catch (err) {
    console.warn("Ignoring malformed rules payload:", payload.toString(), err);
    return;
  }
  renderRules();
}

function onSensorMessage(topic, payload) {
  const m = SENSOR_TOPIC_RE.exec(topic);
  if (!m) return;
  const room = Number(m[1]);
  const sensor = m[2];
  const value = Number.parseInt(payload.toString().trim(), 10);
  if (!Number.isFinite(value)) return;
  const entry = sensors.get(room) || {};
  entry[sensor] = value;
  sensors.set(room, entry);
  renderRooms();
}

function renderRules() {
  const list = $("rule-list");
  $("rules-empty").hidden = rules.length > 0;
  $("rule-new").disabled = !client || rules.length >= MAX_RULES;
  list.replaceChildren();

  for (const r of rules) {
    const item = document.createElement("div");
    item.className = "routine-item" + (r.enabled ? "" : " disabled");

    const info = document.createElement("div");
    info.className = "routine-info";
    const title = document.createElement("div");
    title.className = "routine-title";
    title.textContent = r.name || `Rule #${r.id}`;
    const meta = document.createElement("div");
    meta.className = "routine-meta";
    const condsText = Array.isArray(r.conditions) && r.conditions.length > 0
      ? ` if ${r.conditions.map(formatConditionSummary).join(" AND ")}`
      : "";
    const actionsText = Array.isArray(r.actions) ? r.actions.map(formatActionSummary).join(" · ") : "";
    meta.textContent = `${formatTriggerSummary(r.trigger)}${condsText} → ${actionsText}`;
    info.append(title, meta);

    const controls = document.createElement("div");
    controls.className = "routine-controls";

    const sw = document.createElement("button");
    sw.type = "button";
    sw.className = "switch";
    sw.setAttribute("role", "switch");
    sw.setAttribute("aria-checked", String(Boolean(r.enabled)));
    sw.setAttribute("aria-label", `Enable ${r.name || `rule ${r.id}`}`);
    sw.disabled = !client;
    sw.addEventListener("click", () => {
      const updated = rules.map((entry) => (entry.id === r.id ? { ...entry, enabled: !entry.enabled } : entry));
      publishRules(updated);
    });

    const editBtn = document.createElement("button");
    editBtn.type = "button";
    editBtn.className = "secondary small-btn";
    editBtn.textContent = "Edit";
    editBtn.disabled = !client;
    editBtn.addEventListener("click", () => openRuleForm(r));

    const delBtn = document.createElement("button");
    delBtn.type = "button";
    delBtn.className = "secondary small-btn";
    delBtn.textContent = "Delete";
    delBtn.disabled = !client;
    delBtn.addEventListener("click", () => {
      publishRules(rules.filter((entry) => entry.id !== r.id));
    });

    controls.append(sw, editBtn, delBtn);
    item.append(info, controls);
    list.append(item);
  }
}

function renderConditionRows() {
  const container = $("ru-conditions");
  $("ru-add-cond").disabled = draftRuleConditions.length >= MAX_RULE_CONDITIONS;
  container.replaceChildren();

  draftRuleConditions.forEach((cond, index) => {
    const row = document.createElement("div");
    row.className = "action-row";

    const sensorSel = document.createElement("select");
    for (const [val, label] of [["light", "Light (lux)"], ["motion", "Motion (0/1)"]]) {
      const opt = document.createElement("option");
      opt.value = val;
      opt.textContent = label;
      if (cond.sensor === val) opt.selected = true;
      sensorSel.append(opt);
    }
    sensorSel.addEventListener("change", () => {
      cond.sensor = sensorSel.value;
      if (cond.sensor === "motion" && cond.value > 1) cond.value = 1;
      renderConditionRows();
    });

    const roomSel = document.createElement("select");
    for (const r of [1, 2, 3]) {
      const opt = document.createElement("option");
      opt.value = String(r);
      opt.textContent = `Room ${r}`;
      if (Number(cond.room) === r) opt.selected = true;
      roomSel.append(opt);
    }
    roomSel.addEventListener("change", () => {
      cond.room = Number(roomSel.value);
    });

    const opSel = document.createElement("select");
    for (const op of COMPARE_OPS) {
      const opt = document.createElement("option");
      opt.value = op;
      opt.textContent = op;
      if (cond.op === op) opt.selected = true;
      opSel.append(opt);
    }
    opSel.addEventListener("change", () => {
      cond.op = opSel.value;
    });

    const valInput = document.createElement("input");
    valInput.type = "number";
    valInput.className = "cond-val";
    valInput.min = "0";
    valInput.max = cond.sensor === "motion" ? "1" : "32767";
    valInput.value = String(cond.value);
    valInput.addEventListener("input", () => {
      cond.value = Number.parseInt(valInput.value, 10) || 0;
    });

    const rmBtn = document.createElement("button");
    rmBtn.type = "button";
    rmBtn.className = "secondary small-btn action-remove";
    rmBtn.textContent = "×";
    rmBtn.title = "Remove condition";
    rmBtn.addEventListener("click", () => {
      draftRuleConditions.splice(index, 1);
      renderConditionRows();
    });

    row.append(sensorSel, roomSel, opSel, valInput, rmBtn);
    container.append(row);
  });
}

function renderRuleActionRows() {
  renderActionsInto($("ru-actions"), $("ru-add-action"), draftRuleActions);
}

function openRuleForm(existing = null) {
  showRuleError("");
  editingRuleId = existing ? existing.id : null;
  $("rule-form-title").textContent = existing ? `Edit rule #${existing.id}` : "New rule";
  $("ru-name").value = existing ? existing.name || "" : "";
  if (existing && existing.trigger) {
    const t = existing.trigger;
    const key = t.event === "MOTION" ? `MOTION:${t.value === 0 ? 0 : 1}` : `${t.event}:`;
    $("ru-trigger").value = key;
    $("ru-room").value = String(t.room || 1);
  } else {
    $("ru-trigger").value = "MOTION:1";
    $("ru-room").value = "1";
  }
  draftRuleConditions = Array.isArray(existing?.conditions)
    ? existing.conditions.map((c) => ({ sensor: c.sensor, room: c.room, op: c.op, value: c.value }))
    : [];
  if (existing && Array.isArray(existing.actions) && existing.actions.length > 0) {
    draftRuleActions = existing.actions.map((a) => ({ type: a.type, device: a.device, value: a.value }));
  } else {
    const first = availableDeviceOptions()[0];
    draftRuleActions = [{ type: first.type, device: first.device, value: defaultActionValue(first.type) }];
  }
  renderConditionRows();
  renderRuleActionRows();
  $("rule-form").hidden = false;
  $("ru-name").focus();
}

function closeRuleForm() {
  $("rule-form").hidden = true;
  editingRuleId = null;
  showRuleError("");
}

function showDashboard(visible) {
  $("login").hidden = visible;
  $("dashboard").hidden = !visible;
  $("rooms").hidden = !visible;
  $("routines").hidden = !visible;
  $("rules").hidden = !visible;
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
    renderRoutines();
    renderRules();
    client.subscribe([STATUS_TOPIC, STATE_FILTER, SENSOR_FILTER, ROUTINES_TOPIC, RULES_TOPIC], { qos: 1 }, (err) => {
      if (err) console.error("Subscribe failed:", err);
    });
  });

  client.on("message", (topic, payload) => {
    if (topic === STATUS_TOPIC) onStatusMessage(payload);
    else if (topic === ROUTINES_TOPIC) onRoutinesMessage(payload);
    else if (topic === RULES_TOPIC) onRulesMessage(payload);
    else if (SENSOR_TOPIC_RE.test(topic)) onSensorMessage(topic, payload);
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
  sensors.clear();
  routines = [];
  rules = [];
  closeRoutineForm();
  closeRuleForm();
  $("latency").textContent = "";
  renderStatus();
  renderRooms();
  renderRoutines();
  renderRules();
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
  $("routine-new").addEventListener("click", () => openRoutineForm(null));
  $("routine-cancel").addEventListener("click", closeRoutineForm);
  $("r-add-action").addEventListener("click", () => {
    const options = availableDeviceOptions();
    if (draftActions.length >= Math.min(MAX_ROUTINE_ACTIONS, options.length)) return;
    const used = new Set(draftActions.map((a) => `${a.type}:${a.device}`));
    const next = options.find((o) => !used.has(`${o.type}:${o.device}`));
    if (!next) return;
    draftActions.push({ type: next.type, device: next.device, value: defaultActionValue(next.type) });
    renderActionRows();
  });
  $("routine-form").addEventListener("submit", (event) => {
    event.preventDefault();
    showRoutineError("");
    const name = $("r-name").value.trim();
    const at = $("r-time").value.trim();
    if (!name || !/^\d{2}:\d{2}$/.test(at)) {
      showRoutineError("Enter a routine name and valid HH:MM time.");
      return;
    }
    if (draftDays.size === 0) {
      showRoutineError("Select at least one day.");
      return;
    }
    const keys = new Set(draftActions.map((a) => `${a.type}:${a.device}`));
    if (keys.size !== draftActions.length) {
      showRoutineError("Each device can appear only once per routine.");
      return;
    }
    const existing = editingRoutineId !== null ? routines.find((r) => r.id === editingRoutineId) : null;
    const nextId = existing
      ? existing.id
      : routines.reduce((maxId, r) => Math.max(maxId, Number(r.id) || 0), 0) + 1;
    const entry = {
      id: nextId,
      name,
      trigger: {
        event: "TIME",
        at,
        days: WEEKDAYS.filter((d) => draftDays.has(d.key)).map((d) => d.key),
      },
      conditions: [],
      actions: draftActions.map((a) => ({ type: a.type, device: a.device, value: a.value })),
      enabled: existing ? Boolean(existing.enabled) : true,
    };
    const nextList = existing
      ? routines.map((r) => (r.id === existing.id ? entry : r))
      : [...routines, entry];
    if (publishRoutines(nextList)) closeRoutineForm();
  });

  $("rule-new").addEventListener("click", () => openRuleForm(null));
  $("rule-cancel").addEventListener("click", closeRuleForm);
  $("ru-add-cond").addEventListener("click", () => {
    if (draftRuleConditions.length >= MAX_RULE_CONDITIONS) return;
    const room = Number($("ru-room").value) || 1;
    draftRuleConditions.push({ sensor: "light", room, op: "<", value: 50 });
    renderConditionRows();
  });
  $("ru-add-action").addEventListener("click", () => {
    const options = availableDeviceOptions();
    if (draftRuleActions.length >= Math.min(MAX_ROUTINE_ACTIONS, options.length)) return;
    const used = new Set(draftRuleActions.map((a) => `${a.type}:${a.device}`));
    const next = options.find((o) => !used.has(`${o.type}:${o.device}`));
    if (!next) return;
    draftRuleActions.push({ type: next.type, device: next.device, value: defaultActionValue(next.type) });
    renderRuleActionRows();
  });
  $("rule-form").addEventListener("submit", (event) => {
    event.preventDefault();
    showRuleError("");
    const name = $("ru-name").value.trim();
    if (!name) {
      showRuleError("Enter a rule name.");
      return;
    }
    const keys = new Set(draftRuleActions.map((a) => `${a.type}:${a.device}`));
    if (keys.size !== draftRuleActions.length) {
      showRuleError("Each device can appear only once per rule.");
      return;
    }
    const [ev, valStr] = $("ru-trigger").value.split(":");
    const room = Number($("ru-room").value) || 1;
    const trigger = { event: ev, room };
    if (valStr !== "") trigger.value = Number(valStr);

    const existing = editingRuleId !== null ? rules.find((r) => r.id === editingRuleId) : null;
    const nextId = existing
      ? existing.id
      : rules.reduce((maxId, r) => Math.max(maxId, Number(r.id) || 0), 0) + 1;
    const entry = {
      id: nextId,
      name,
      trigger,
      conditions: draftRuleConditions.map((c) => ({
        sensor: c.sensor,
        room: Number(c.room),
        op: c.op,
        value: Number(c.value) || 0,
      })),
      actions: draftRuleActions.map((a) => ({ type: a.type, device: a.device, value: a.value })),
      enabled: existing ? Boolean(existing.enabled) : true,
    };
    const nextList = existing
      ? rules.map((r) => (r.id === existing.id ? entry : r))
      : [...rules, entry];
    if (publishRules(nextList)) closeRuleForm();
  });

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
