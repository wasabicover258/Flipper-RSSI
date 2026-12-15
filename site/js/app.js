// Page logic: connect (Web Serial port picker), flash, test console, downloads.
// SPDX-License-Identifier: MIT
import { AmebaDFlasher, REGIONS, FlashError } from "./amebad.js";
import { WebSerialTransport } from "./transport.js";
import { SimDevice, SimTransport } from "./sim.js";

const $ = (id) => document.getElementById(id);
const SIM = new URLSearchParams(location.search).has("sim");
const CH340_VID = 0x1a86;

const st = {
  t: null, // transport
  port: null,
  simDev: null,
  flashing: false,
  manifest: null,
  line: "",
  aps: [],
  scanning: false,
  scanTimer: null,
  track: null,
  feat: [],
  sta: null,
  pingTimer: null,
};

// ---------------------------------------------------------------- helpers
function setStatus(el, text, cls = "") {
  el.textContent = text;
  el.className = "status " + cls;
}
function appendLog(el, text) {
  el.textContent += text + "\n";
  el.scrollTop = el.scrollHeight;
}
function fmtSize(n) {
  return n >= 1024 * 1024 ? (n / 1048576).toFixed(2) + " MB" : (n / 1024).toFixed(1) + " KB";
}
async function sha256hex(buf) {
  const d = await crypto.subtle.digest("SHA-256", buf);
  return Array.from(new Uint8Array(d), (b) => b.toString(16).padStart(2, "0")).join("");
}
function connected() {
  return !!st.t;
}

function updateButtons() {
  const c = connected();
  const target = document.querySelector('input[name="target"]:checked').value;
  $("lbl-recovery").hidden = target !== "5ghost";
  const ready = c && !st.flashing && st.manifest && $("chk-detached").checked &&
    (target !== "5ghost" || $("chk-recovery").checked);
  $("btn-flash").disabled = !ready;
  for (const id of ["btn-hello", "btn-scan", "btn-raw", "raw-cmd"]) $(id).disabled = !c || st.flashing;
  $("btn-scan").disabled = !c || st.flashing || st.scanning;
  $("btn-stop").disabled = !c || st.flashing;
  $("btn-connect").hidden = c;
  $("btn-disconnect").hidden = !c;
  $("btn-disconnect").disabled = st.flashing;
  document.querySelectorAll("#ap-table button").forEach((b) => (b.disabled = !c || st.flashing || st.scanning));
}

// ---------------------------------------------------------------- connection
async function connect() {
  try {
    if (SIM) {
      st.simDev = new SimDevice({ idleSyncMs: 150 });
      st.t = new SimTransport(st.simDev);
      await st.t.open();
      setStatus($("conn-status"), "Verbunden: Simulator", "ok");
    } else {
      const port = await navigator.serial.requestPort();
      const t = new WebSerialTransport(port);
      await t.open(115200);
      st.port = port;
      st.t = t;
      const info = port.getInfo();
      const chip = info.usbVendorId === CH340_VID ? " (CH340 – passt zum 5Ghost/BW16)" : "";
      const id = info.usbVendorId !== undefined
        ? "USB " + info.usbVendorId.toString(16).padStart(4, "0") + ":" + (info.usbProductId || 0).toString(16).padStart(4, "0")
        : "serieller Port";
      setStatus($("conn-status"), "Verbunden: " + id + chip + ", 115200 Baud", "ok");
    }
    st.t.onData(onBytes);
  } catch (e) {
    if (e && e.name === "NotFoundError") setStatus($("conn-status"), "Kein Port gewählt");
    else setStatus($("conn-status"), "Verbindung fehlgeschlagen: " + (e.message || e) +
      " – ist der Port in einem anderen Programm geöffnet (Arduino, qFlipper, Terminal)?", "err");
    st.t = null;
  }
  updateButtons();
}

async function disconnect() {
  stopTracking(false);
  if (st.t) await st.t.close();
  if (st.simDev) st.simDev.stop();
  st.t = null;
  st.port = null;
  st.simDev = null;
  setStatus($("conn-status"), "Nicht verbunden");
  updateButtons();
}

if ("serial" in navigator) {
  navigator.serial.addEventListener("disconnect", (ev) => {
    if (st.port && ev.target === st.port) {
      st.t = null;
      st.port = null;
      stopTracking(false);
      setStatus($("conn-status"), "Gerät getrennt", "err");
      updateButtons();
    }
  });
}

// ---------------------------------------------------------------- flashing
async function loadImages() {
  const fw = st.manifest.firmware.files;
  const get = async (name) => {
    const e = fw[name];
    const r = await fetch("files/" + e.file, { cache: "no-store" });
    if (!r.ok) throw new FlashError(e.file + " nicht ladbar (" + r.status + ")");
    const buf = await r.arrayBuffer();
    const h = await sha256hex(buf);
    if (h !== e.sha256 || buf.byteLength !== e.size) throw new FlashError(e.file + ": Prüfsumme passt nicht");
    return new Uint8Array(buf);
  };
  const loader = await get("imgtool_flashloader_amebad.bin");
  const images = [];
  for (const r of REGIONS) images.push({ data: await get(r.name) });
  return { loader, images };
}

async function doFlash() {
  const log = $("flash-log");
  log.textContent = "";
  $("flash-log-wrap").open = true;
  const auto = document.querySelector('input[name="mode"]:checked').value === "auto";
  const target = document.querySelector('input[name="target"]:checked').value;
  const sure = confirm(
    "Firmware " + st.manifest.firmware.version + " auf das " + (target === "5ghost" ? "5Ghost-Board" : "BW16-Board") +
    " flashen?\n\nDie bisherige Firmware wird überschrieben. Zurück geht es über den offiziellen Flasher.");
  if (!sure) return;

  stopTracking(true);
  st.flashing = true;
  updateButtons();
  $("progress").hidden = false;
  setStatus($("flash-status"), "Läuft – Board nicht abziehen …");
  const bar = $("progress-bar"), label = $("progress-label");
  const progress = (f, l) => {
    bar.style.width = (f * 100).toFixed(1) + "%";
    label.textContent = Math.round(f * 100) + " % · " + l;
  };
  progress(0, "Dateien laden");
  let flasher = null;
  try {
    const { loader, images } = await loadImages();
    appendLog(log, "Dateien geladen und SHA-256 geprüft.");
    st.t.clear();
    flasher = new AmebaDFlasher(st.t, { log: (s) => appendLog(log, s), progress });
    const t0 = Date.now();
    const res = await flasher.flash(images, loader, { autoMode: auto, checkTail: true });
    const secs = ((Date.now() - t0) / 1000).toFixed(0);
    if (res.tailUnchanged === false) {
      setStatus($("flash-status"), "Geschrieben und geprüft, ABER die Prüfsumme des letzten Sektors hat sich geändert. Bitte Protokoll sichern und melden.", "err");
    } else {
      setStatus($("flash-status"), "Fertig in " + secs + " s. Alle Prüfsummen stimmen, letzter Sektor unverändert." +
        (auto ? " Board startet neu – jetzt unter 3. testen." : " Jetzt RST am Board drücken, dann unter 3. testen."), "ok");
    }
  } catch (e) {
    const msg = e instanceof FlashError ? e.message : (e.message || String(e));
    appendLog(log, "FEHLER: " + msg);
    const erased = flasher && flasher.erased;
    setStatus($("flash-status"), "Abgebrochen: " + msg + (erased
      ? " – Das Board hat jetzt keine vollständige Firmware. Einfach erneut flashen (ggf. Download-Modus von Hand) oder den offiziellen Flasher nutzen."
      : " – Am Flash wurde nichts verändert." + (auto ? " Falls das automatische Umschalten nicht klappt: Download-Modus „von Hand“ wählen." : "")), "err");
    try { if (auto) await new AmebaDFlasher(st.t).resetToApp(); } catch (e2) { /* ignore */ }
  } finally {
    st.flashing = false;
    st.t && st.t.clear();
    updateButtons();
  }
}

// ---------------------------------------------------------------- console
function onBytes(bytes) {
  if (st.flashing) return; // the flasher reads the queue itself
  st.t.clear();
  for (const b of bytes) {
    if (b === 10) {
      const line = st.line.replace(/\r$/, "");
      st.line = "";
      onLine(line);
    } else if (st.line.length < 400) {
      st.line += String.fromCharCode(b);
    }
  }
}

function send(cmd) {
  if (!connected() || st.flashing) return;
  appendLog($("console-log"), ">> " + cmd);
  st.t.write(new TextEncoder().encode(cmd + "\n"));
}

function pctDecode(s) {
  const out = [];
  for (let i = 0; i < s.length; i++) {
    if (s[i] === "%") {
      const h = s.slice(i + 1, i + 3);
      if (!/^[0-9A-Fa-f]{2}$/.test(h)) return null;
      out.push(parseInt(h, 16));
      i += 2;
    } else out.push(s.charCodeAt(i) & 0xff);
  }
  return new Uint8Array(out);
}

function parseAp(line) {
  const ext = line.startsWith("AP2:");
  const body = line.slice(ext ? 4 : 3);
  const bar = body.indexOf("|");
  if (bar < 1 || !/^\d+$/.test(body.slice(0, bar))) return null;
  const rest = body.slice(bar + 1);
  for (const n of [5, 4]) {
    const parts = rest.split("|");
    if (parts.length < n + 1) continue;
    const tail = parts.slice(parts.length - n);
    const ssidRaw = parts.slice(0, parts.length - n).join("|");
    if (!/^[0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5}$/.test(tail[0])) continue;
    const bytes = ext ? pctDecode(ssidRaw) : Uint8Array.from(ssidRaw, (c) => c.charCodeAt(0) & 0xff);
    if (!bytes) return null;
    return {
      ssid: new TextDecoder("utf-8").decode(bytes),
      bssid: tail[0].toUpperCase(),
      ch: parseInt(tail[1], 10),
      sec: parseInt(tail[2], 10),
      rssi: parseInt(tail[3], 10),
    };
  }
  return null;
}

function secLabel(sec) {
  const n = [];
  if (sec & 0x800000) n.push("WPA3");
  if (sec & 0x400000) n.push("WPA2");
  if (sec & 0x200000) n.push("WPA");
  if (sec & 0x1) n.push("WEP");
  return n.length ? n.join("/") : sec === 0 ? "offen" : "0x" + sec.toString(16);
}

function onLine(line) {
  appendLog($("console-log"), "<< " + line);
  if (line.startsWith("IDENT:")) {
    const kv = Object.fromEntries(line.slice(6).split(";").map((p) => p.split("=")).filter((p) => p.length === 2));
    const own = kv.brand === "WRF";
    st.feat = own && kv.feat ? kv.feat.split(",") : [];
    if (st.aps.length) renderAps();
    setStatus($("ident"), "Board: " + (kv.brand || "?") + ", Firmware " + (kv.fw || "?") + ", Protokoll " + (kv.proto || "?") +
      (own ? " – WRF-Firmware läuft" : " – fremde Firmware (z. B. Original); RSSI-Verfolgung nur mit WRF"), own ? "ok" : "");
  } else if (line.startsWith("AP:") || line.startsWith("AP2:")) {
    const ap = parseAp(line);
    if (ap) st.aps.push(ap);
  } else if (line === "SCAN:OK" || line.startsWith("SCAN:ERR")) {
    st.scanning = false;
    clearTimeout(st.scanTimer);
    if (line === "SCAN:OK") {
      renderAps();
      setStatus($("ident"), st.aps.length + " Netze gefunden (" + st.aps.filter((a) => a.ch <= 14).length + " × 2,4 GHz, " +
        st.aps.filter((a) => a.ch > 14).length + " × 5 GHz)", "ok");
    } else setStatus($("ident"), "Scan fehlgeschlagen: " + line, "err");
    updateButtons();
  } else if (line === "STAS:END") {
    if (st.sta) $("sta-status").textContent = "Beendet vom Board (Stopp oder 60 s ohne Befehl).";
    stopStations(false);
  } else if (line.startsWith("STAS:")) {
    onStaStatus(line.slice(5).split("|"));
  } else if (line.startsWith("STA2:")) {
    onSta(line.slice(5).split("|"));
  } else if (line.startsWith("RSSI:") && line !== "RSSI:END") {
    onRssi(line.slice(5).split("|"));
  } else if (line === "RSSI:END") {
    if (st.track) setStatus($("ident"), "Verfolgung beendet");
    stopTracking(false);
  } else if (line.startsWith("ERR:")) {
    setStatus($("ident"), "Board meldet: " + line, "err");
    if (line.startsWith("ERR:RSSI_START")) stopTracking(false);
    if (line.startsWith("ERR:STA_START")) {
      if (st.sta) $("sta-status").textContent = "Abgelehnt: " + line;
      stopStations(false);
    }
  }
}

function renderAps() {
  const tb = $("ap-table").querySelector("tbody");
  tb.textContent = "";
  st.aps.sort((a, b) => b.rssi - a.rssi).forEach((ap) => {
    const tr = document.createElement("tr");
    const cells = [ap.ssid || "‹versteckt›", ap.bssid, String(ap.ch), secLabel(ap.sec), String(ap.rssi)];
    cells.forEach((c, i) => {
      const td = document.createElement("td");
      td.textContent = c; // SSIDs are untrusted: never innerHTML
      if (i === 1) td.className = "mono";
      if (i === 2 || i === 4) td.className = "r";
      tr.appendChild(td);
    });
    const td = document.createElement("td");
    const b = document.createElement("button");
    b.textContent = "Verfolgen";
    b.addEventListener("click", () => startTracking(ap));
    td.appendChild(b);
    if (st.feat.includes("sta_scan")) {
      const b2 = document.createElement("button");
      b2.textContent = "Stationen";
      b2.addEventListener("click", () => startStations(ap));
      td.appendChild(b2);
    }
    tr.appendChild(td);
    tb.appendChild(tr);
  });
  $("ap-wrap").hidden = st.aps.length === 0;
  updateButtons();
}

function startTracking(ap) {
  stopStations(true);
  $("sta").hidden = true;
  stopTracking(true);
  st.track = { ap, vals: [], prevAvg: null, count: 0, t0: Date.now() };
  $("track").hidden = false;
  $("track-name").textContent = ap.ssid || "‹versteckt›";
  $("track-bssid").textContent = ap.bssid;
  $("track-ch").textContent = String(ap.ch);
  $("track-rssi").textContent = "–";
  $("track-trend").textContent = "";
  $("track-rate").textContent = "warte auf Werte";
  send("RSSI_START " + ap.bssid + " " + ap.ch);
  st.pingTimer = setInterval(() => send("PING"), 10000); // keeps the stream alive (firmware ends it after 60 s silence)
}

// ---- passive station overview (WRF firmware >= 0.2.0, feature "sta_scan")
const STA_FRESH_MS = 10000;

function staAssess(flags, last) {
  if (last === "L") return "Abmeldung gesehen";
  if (flags.includes("D") || flags.includes("R")) return "wahrsch. zugeordnet";
  if (flags.includes("A") || flags.includes("U")) return "Anmeldung gesehen";
  return "nur beobachtet";
}

function startStations(ap) {
  stopTracking(true);
  $("track").hidden = true;
  stopStations(true);
  st.sta = { ap, rows: new Map(), status: null, t0: Date.now() };
  $("sta").hidden = false;
  $("sta-name").textContent = ap.ssid || "‹versteckt›";
  $("sta-bssid").textContent = ap.bssid;
  $("sta-ch").textContent = String(ap.ch);
  $("sta-status").textContent = "startet …";
  $("sta-table").querySelector("tbody").textContent = "";
  send("STA_START " + ap.bssid + " " + ap.ch);
  st.pingTimer = setInterval(() => send("PING"), 10000);
  st.staTimer = setTimeout(function check() {
    if (!st.sta) return;
    const silent = Date.now() - (st.sta.statusAt || st.sta.t0);
    if (silent > 4000) $("sta-status").textContent = "Keine Antwort vom Board seit " + Math.round(silent / 1000) + " s.";
    st.staTimer = setTimeout(check, 1000);
  }, 1000);
}

function stopStations(sendStop) {
  if (st.sta && sendStop) {
    send("STA_STOP");
    $("sta-status").textContent = "Gestoppt. " + $("sta-status").textContent;
  }
  if (st.sta) {
    clearInterval(st.pingTimer);
    st.pingTimer = null;
    clearTimeout(st.staTimer);
  }
  st.sta = null;
}

function onStaStatus(p) {
  const s = st.sta;
  if (!s || p.length !== 7 || p[0].toUpperCase() !== s.ap.bssid) return;
  s.status = p;
  s.statusAt = Date.now();
  const full = parseInt(p[5], 10) > 0 ? " · Tabelle voll, ältere Einträge verdrängt" : "";
  $("sta-status").textContent = p[2] + " Stationen gesehen · " + p[4] + " Frames dieser BSSID · läuft seit " +
    Math.round(parseInt(p[6], 10) / 1000) + " s" + full;
}

function onSta(p) {
  const s = st.sta;
  if (!s || !s.status || p.length !== 8 || !/^([0-9A-F]{2}:){5}[0-9A-F]{2}$/i.test(p[0])) return;
  const row = { mac: p[0].toUpperCase(), flags: p[1], last: p[2], rssi: p[3], rssiAge: p[4], frames: p[5], lastAgo: p[7],
    at: Date.now() };
  const old = s.rows.get(row.mac);
  if (row.rssi === "-" && old && old.rssi !== "-") {
    row.rssi = old.rssi; // keep the last valid value, its age keeps growing
    row.rssiAge = String(parseInt(old.rssiAge, 10) + (row.at - old.at));
  }
  s.rows.set(row.mac, row);
  renderStations();
}

function renderStations() {
  const tb = $("sta-table").querySelector("tbody");
  tb.textContent = "";
  for (const r of st.sta.rows.values()) {
    const tr = document.createElement("tr");
    const random = (parseInt(r.mac.slice(0, 2), 16) & 2) !== 0 ? " (zufällig)" : "";
    let rssi = "–";
    if (r.rssi !== "-") rssi = parseInt(r.rssiAge, 10) <= STA_FRESH_MS ? r.rssi : "alt " + r.rssi;
    const cells = [r.mac + random, staAssess(r.flags, r.last), r.flags + " (zuletzt " + r.last + ")", rssi,
      "vor " + Math.round(parseInt(r.lastAgo, 10) / 1000) + " s", r.frames];
    cells.forEach((c, i) => {
      const td = document.createElement("td");
      td.textContent = c; // values from the serial port: never innerHTML
      if (i === 0) td.className = "mono";
      if (i >= 3) td.className = "r";
      tr.appendChild(td);
    });
    tb.appendChild(tr);
  }
}

function stopTracking(sendStop) {
  if (st.pingTimer) clearInterval(st.pingTimer);
  st.pingTimer = null;
  if (st.track && sendStop) send("RSSI_STOP");
  st.track = null;
}

function onRssi(p) {
  const tr = st.track;
  if (!tr || p.length !== 4 || p[0].toUpperCase() !== tr.ap.bssid) return;
  tr.count++;
  if (p[2] !== "-") {
    tr.vals.push(parseInt(p[2], 10));
    if (tr.vals.length > 5) tr.vals.shift();
  }
  const rate = tr.count / Math.max(1, (Date.now() - tr.t0) / 1000);
  $("track-rate").textContent = rate.toFixed(1) + " Werte/s" + (p[2] === "-" ? " · letzter Wert: kein Frame empfangen" : "");
  if (!tr.vals.length) return;
  const avg = tr.vals.reduce((a, b) => a + b, 0) / tr.vals.length;
  $("track-rssi").textContent = String(Math.round(avg));
  if (tr.prevAvg !== null && tr.count % 4 === 0) {
    const d = avg - tr.prevAvg;
    $("track-trend").textContent = d > 2 ? "▲ stärker" : d < -2 ? "▼ schwächer" : "● gleich";
    tr.prevAvg = avg;
  } else if (tr.prevAvg === null) tr.prevAvg = avg;
}

// ---------------------------------------------------------------- downloads
function renderDownloads() {
  const m = st.manifest;
  $("fw-version").textContent = m.firmware.version;
  const app = m.firmware.files["km0_km4_image2.bin"];
  const end = 0x08006000 + Math.ceil(app.size / 4096) * 4096;
  $("fw-end").textContent = "0x" + end.toString(16).toUpperCase().padStart(8, "0");
  const li = (e, text) => {
    const l = document.createElement("li");
    const a = document.createElement("a");
    a.href = "files/" + e.file;
    a.download = e.file;
    a.textContent = text || e.file;
    l.appendChild(a);
    const s = document.createElement("span");
    s.className = "small";
    s.textContent = " · " + fmtSize(e.size) + " · SHA-256 " + e.sha256.slice(0, 16) + "…";
    l.appendChild(s);
    return l;
  };
  m.fap.forEach((e) => $("fap-list").appendChild(li(e, e.file + " (API " + e.api + ")")));
  Object.values(m.firmware.files).forEach((e) => $("fw-list").appendChild(li(e)));
}

// ---------------------------------------------------------------- init
async function init() {
  if (SIM) $("simbanner").hidden = false;
  if (!SIM && !("serial" in navigator)) {
    $("unsupported").hidden = false;
    $("btn-connect").disabled = true;
  }
  try {
    const r = await fetch("files/manifest.json", { cache: "no-store" });
    st.manifest = await r.json();
    renderDownloads();
  } catch (e) {
    setStatus($("flash-status"), "Firmware-Dateien nicht gefunden (files/manifest.json).", "err");
  }
  $("btn-connect").addEventListener("click", connect);
  $("btn-disconnect").addEventListener("click", disconnect);
  $("btn-flash").addEventListener("click", doFlash);
  $("btn-hello").addEventListener("click", () => send("HELLO"));
  $("btn-scan").addEventListener("click", () => {
    st.aps = [];
    stopTracking(true);
    stopStations(true);
    $("track").hidden = true;
    $("sta").hidden = true;
    st.scanning = true;
    setStatus($("ident"), "Scanne 2,4 + 5 GHz …");
    send("LISTAP");
    st.scanTimer = setTimeout(() => {
      st.scanning = false;
      setStatus($("ident"), "Keine Antwort auf den Scan (30 s). Läuft die richtige Firmware? Kennung abfragen.", "err");
      updateButtons();
    }, 30000);
    updateButtons();
  });
  $("btn-stop").addEventListener("click", () => {
    stopTracking(true);
    stopStations(true);
    send("STOP");
    st.scanning = false;
    clearTimeout(st.scanTimer);
    updateButtons();
  });
  const raw = () => {
    const v = $("raw-cmd").value.trim();
    if (v) send(v);
    $("raw-cmd").value = "";
  };
  $("btn-raw").addEventListener("click", raw);
  $("raw-cmd").addEventListener("keydown", (e) => e.key === "Enter" && raw());
  document.querySelectorAll('input[name="target"], #chk-detached, #chk-recovery').forEach((el) =>
    el.addEventListener("change", updateButtons));
  window.addEventListener("beforeunload", (e) => {
    if (st.flashing) {
      e.preventDefault();
      e.returnValue = "";
    }
  });
  updateButtons();
}

init();
