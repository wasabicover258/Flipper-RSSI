// Simulated RTL8720DN for tests and the ?sim=1 demo mode. It follows the protocol as the
// published Realtek upload tool expects it (see amebad.js); it is NOT a model of real silicon
// timing and proves nothing about real hardware. It records every erase and write.
// After a reset into normal mode it answers like the WRF firmware (HELLO, LISTAP, RSSI_*, STA_*).
// Station data are SYNTHETIC: MACs 02:53:49:4D:00:xx ("SIM", locally administered).
// SPDX-License-Identifier: MIT

import { ByteQueue } from "./transport.js";
import { checksum8, checksum32, SYNC, ACK } from "./amebad.js";

const FLASH_SIZE = 4 * 1024 * 1024;
const NAK_ERR = 0xee; // error byte the simulator sends for anything unexpected
export const SIM_FW = "0.2.0";
const SIM_FEAT = "listap,rssi_track,sta_scan";
// Stock PINGEQUA 5Ghost firmware (closed source) as seen on the UART: proto=1, single-letter
// caps, AP: lines, per-target RADAR stream and the one-shot STASCAN client list. 'R' = Signal Radar.
export const SIM_STOCK_FW = "3.0.0";
const SIM_STOCK_CAPS = "DSEBHLICKR";

// Synthetic stations for STA_START: [mac suffix, appears after s, flags, last event, rssi or null, frames/s]
const SIM_STATIONS = [
  ["01", 1, "DR", "D", -55, 6],
  ["02", 2, "R", "R", null, 2],
  ["03", 3, "P", "P", -82, 0.2],
  ["04", 4, "AU", "A", -70, 1],
];

// One STA2 line for a synthetic station at ms since start (same field rules as the firmware).
export function simStationLine(s, ms) {
  const [suffix, appear, flags0, last0, rssi0, rate] = s;
  const first = ms - appear * 1000;
  let flags = flags0, last = last0, rssi = rssi0;
  if (suffix === "04" && first > 8000) {
    flags = "DAUL"; // associated, sent data, then a deauth was seen
    last = "L";
  }
  const frames = Math.max(1, Math.floor((first / 1000) * rate) + 1);
  const lastAgo = Math.min(first, rate >= 1 ? 200 : first % 5000);
  const r = rssi === null ? "-" : String(Math.round(rssi + 3 * Math.sin(ms / 3000)));
  const age = rssi === null ? "-" : String(lastAgo);
  return "STA2:02:53:49:4D:00:" + suffix + "|" + flags + "|" + last + "|" + r + "|" + age + "|" + frames + "|" + first +
    "|" + lastAgo + "\n";
}

export class SimDevice {
  constructor({ idleSyncMs = 150, faults = {}, fw = "wrf" } = {}) {
    this.idleSyncMs = idleSyncMs;
    this.fw = fw === "stock" ? "stock" : "wrf"; // which firmware the app mode emulates
    this.faults = faults; // {refuseTailQuery, corruptWriteAt, nakPacket}
    this.flash = new Uint8Array(FLASH_SIZE);
    for (let i = 0; i < FLASH_SIZE; i++) this.flash[i] = (i * 7 + (i >> 11)) & 0xff;
    // recognisable "UID" content in the last sector of 2 MB and 4 MB
    for (let i = 0; i < 4096; i++) {
      this.flash[0x1ff000 + i] = (0xa5 ^ i) & 0xff;
      this.flash[0x3ff000 + i] = (0x5a ^ i) & 0xff;
    }
    this.ram = new Uint8Array(0x100000);
    this.erases = [];
    this.writes = [];
    this.mode = "app"; // app | rom | loader
    this.rx = [];
    this.out = new ByteQueue();
    this.dtr = false;
    this.rts = false;
    this.expectSeq = 1;
    this.lastActivity = Date.now();
    this.timer = setInterval(() => this._idle(), Math.max(10, Math.floor(this.idleSyncMs / 3)));
    this.app = { line: "", tracking: null, stations: null, timers: [] };
    this.loaderLoaded = false;
  }

  stop() {
    clearInterval(this.timer);
    this.app.timers.forEach(clearTimeout);
  }

  _send(bytes) {
    setTimeout(() => this.out.push(Uint8Array.from(bytes)), 1);
  }

  _idle() {
    if ((this.mode === "rom" || this.mode === "loader") && this.rx.length === 0 &&
        Date.now() - this.lastActivity >= this.idleSyncMs) {
      this.lastActivity = Date.now();
      this._send([SYNC]);
    }
  }

  // ---- modem lines: RTS asserted = reset, DTR asserted while leaving reset = download mode
  setSignals({ dtr, rts }) {
    const wasReset = this.rts;
    this.dtr = dtr;
    this.rts = rts;
    if (wasReset && !rts) this._boot(dtr);
  }

  _boot(downloadStrap) {
    this.rx = [];
    this.expectSeq = 1;
    this.loaderLoaded = false;
    this.app.tracking = null;
    this.app.stations = null;
    if (downloadStrap) {
      this.mode = "rom";
      this._send(Array.from("\r\n#Flash Download start\r\n", (c) => c.charCodeAt(0)));
      this.lastActivity = Date.now();
    } else {
      this.mode = "app";
      if (this.fw === "stock")
        this._sendText("\n# 5Ghost firmware " + SIM_STOCK_FW + " ready (SIMULATOR)\n");
      else
        this._sendText("\n# WRF firmware " + SIM_FW + " ready, radio=ok (SIMULATOR)\n");
    }
  }

  // ---- host -> device
  write(bytes) {
    this.lastActivity = Date.now();
    if (this.mode === "app") {
      for (const b of bytes) this._appByte(b);
      return;
    }
    for (const b of bytes) this.rx.push(b);
    this._process();
  }

  _ack() {
    this.lastActivity = Date.now();
    this._send([ACK]);
  }

  _process() {
    for (;;) {
      if (this.rx.length === 0) return;
      const c = this.rx[0];
      const need = { 0x07: 1, 0x04: 1, 0x26: 4, 0x17: 6, 0x27: 7, 0x02: 1032 }[c];
      if (need === undefined) {
        this.rx.shift();
        this._send([NAK_ERR]);
        continue;
      }
      if (this.rx.length < need) return;
      const p = Uint8Array.from(this.rx.splice(0, need));
      this._command(p);
    }
  }

  _command(p) {
    const loader = this.mode === "loader";
    switch (p[0]) {
      case 0x07:
        return this._ack();
      case 0x04:
        if (!loader) {
          if (!this.loaderLoaded) return this._send([NAK_ERR]);
          this.mode = "loader";
          this.expectSeq = 1;
        }
        this.expectSeq = 1;
        return this._ack();
      case 0x26:
        return loader ? this._ack() : this._send([NAK_ERR]);
      case 0x17: {
        if (!loader) return this._send([NAK_ERR]);
        const off = p[1] | (p[2] << 8) | (p[3] << 16);
        const count = p[4] | (p[5] << 8);
        if (off % 4096) return this._send([NAK_ERR]);
        this.erases.push({ off, size: count * 4096 });
        this.flash.fill(0xff, off, off + count * 4096);
        return this._ack();
      }
      case 0x27: {
        if (!loader) return this._send([NAK_ERR]);
        const off = p[1] | (p[2] << 8) | (p[3] << 16);
        const size = p[4] | (p[5] << 8) | (p[6] << 16);
        if (this.faults.refuseTailQuery && off >= 0x1f0000) return this._send([NAK_ERR]);
        const sum = checksum32(this.flash.subarray(off, off + size));
        this.lastActivity = Date.now();
        return this._send([0x27, sum & 0xff, (sum >>> 8) & 0xff, (sum >>> 16) & 0xff, (sum >>> 24) & 0xff]);
      }
      case 0x02: {
        const seq = p[1];
        if (((~seq) & 0xff) !== p[2] || seq !== this.expectSeq || checksum8(p, 1031) !== p[1031])
          return this._send([NAK_ERR]);
        const addr = (p[3] | (p[4] << 8) | (p[5] << 16) | (p[6] << 24)) >>> 0;
        const data = p.subarray(7, 1031);
        if (this.faults.nakPacket && this.faults.nakPacket === this.writes.length + 1) return this._send([NAK_ERR]);
        this.expectSeq = (this.expectSeq + 1) & 0xff;
        if (!loader) {
          if (addr < 0x82000 || addr + 1024 > 0x84000) return this._send([NAK_ERR]);
          this.ram.set(data, addr);
          this.loaderLoaded = true;
          return this._ack();
        }
        if (addr < 0x08000000 || addr + 1024 > 0x08000000 + FLASH_SIZE) return this._send([NAK_ERR]);
        const off = addr - 0x08000000;
        this.writes.push({ off, size: 1024 });
        for (let i = 0; i < 1024; i++) this.flash[off + i] &= data[i]; // NOR: only 1 -> 0
        if (this.faults.corruptWriteAt !== undefined && this.faults.corruptWriteAt === off) this.flash[off] ^= 0x01;
        return this._ack();
      }
    }
  }

  // ---- minimal WRF firmware behaviour for the demo
  _sendText(s) {
    this._send(Array.from(s, (c) => c.charCodeAt(0)));
  }

  _appByte(b) {
    if (b === 10) {
      const line = this.app.line.replace(/\r$/, "");
      this.app.line = "";
      this._appLine(line.trim());
    } else if (this.app.line.length < 96) {
      this.app.line += String.fromCharCode(b);
    }
  }

  _endStations() {
    if (this.app.stations) {
      this.app.stations = null;
      this._sendText("STAS:END\n");
    }
  }

  _appLine(cmd) {
    if (this.fw === "stock") return this._appLineStock(cmd);
    const parts = cmd.split(/\s+/);
    const aps = [
      ["HomeNet", "02:11:22:33:44:01", 6, 4194308, -48, 1],
      ["HomeNet-5G", "02:11:22:33:44:02", 44, 12582916, -61, 2],
      ["Pipe%7CName", "02:11:22:33:44:03", 11, 4194308, -77, 0],
      ["Caf%C3%A9", "02:11:22:33:44:04", 149, 8388612, -83, 2],
      ["", "02:11:22:33:44:05", 1, 0, -90, 0],
    ];
    switch (parts[0]) {
      case "HELLO":
        return this._sendText("IDENT:brand=WRF;fw=" + SIM_FW + ";proto=2;feat=" + SIM_FEAT + "\n");
      case "CAPS":
        return this._sendText("CAPS:" + SIM_FEAT + "\n");
      case "PING":
        return this._sendText("PONG\n");
      case "STOP":
        this.app.tracking = null;
        this.app.stations = null;
        return;
      case "LISTAP":
        this.app.timers.push(setTimeout(() => {
          let s = "";
          aps.forEach((a, i) => (s += "AP2:" + i + "|" + a.join("|") + "\n"));
          this._sendText(s + "SCAN:OK\n# sweep finished, channels refused by driver: 0\n");
        }, 1500));
        return;
      case "RSSI_START": {
        if (parts.length !== 3) return this._sendText("ERR:CMD:args\n");
        const t0 = Date.now();
        const tr = { bssid: parts[1].toUpperCase(), ch: parts[2] };
        this._endStations();
        this.app.tracking = tr;
        const tick = () => {
          if (this.app.tracking !== tr) return;
          const ms = Date.now() - t0;
          const v = Math.round(-60 + 12 * Math.sin(ms / 4000));
          this._sendText("RSSI:" + tr.bssid + "|" + tr.ch + "|" + ((ms / 500) % 9 < 1 ? "-" : v) + "|" + ms + "\n");
          this.app.timers.push(setTimeout(tick, 500));
        };
        this.app.timers.push(setTimeout(tick, 500));
        return;
      }
      case "STA_START": {
        if (parts.length !== 3 || !/^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$/.test(parts[1])) return this._sendText("ERR:CMD:args\n");
        this.app.tracking = null;
        this._endStations();
        const t0 = Date.now();
        const job = { bssid: parts[1].toUpperCase(), ch: parts[2] };
        this.app.stations = job;
        const tick = () => {
          if (this.app.stations !== job) return;
          const ms = Date.now() - t0;
          const seen = SIM_STATIONS.filter((s) => ms >= s[1] * 1000);
          let out = "STAS:" + job.bssid + "|" + job.ch + "|" + seen.length + "|" + Math.floor(ms / 7) + "|" +
            Math.floor(ms / 40) + "|0|" + ms + "\n";
          seen.forEach((s) => (out += simStationLine(s, ms)));
          this._sendText(out);
          this.app.timers.push(setTimeout(tick, 1000));
        };
        this.app.timers.push(setTimeout(tick, 1000));
        return;
      }
      case "STA_STOP":
        this._endStations();
        return;
      case "RSSI_STOP":
        if (this.app.tracking) {
          this.app.tracking = null;
          this._sendText("RSSI:END\n");
        }
        return;
      case "":
        return;
      default:
        return this._sendText("ERR:UNKNOWN\n");
    }
  }

  // ---- minimal STOCK 5Ghost firmware behaviour (proto=1, AP:, RADAR, STASCAN)
  _appLineStock(cmd) {
    const parts = cmd.split(/\s+/);
    // AP: lines are not percent-encoded; keep SSIDs free of '|'.
    const aps = [
      ["HomeNet", "02:11:22:33:44:01", 6, 4194308, -48, 1],
      ["HomeNet-5G", "02:11:22:33:44:02", 44, 12582916, -61, 2],
      ["Guest", "02:11:22:33:44:03", 11, 4194308, -77, 0],
      ["Lab-5G", "02:11:22:33:44:04", 149, 8388612, -83, 2],
      ["", "02:11:22:33:44:05", 1, 0, -90, 0],
    ];
    // Synthetic STASCAN clients: [mac12, rssi or null, frames]
    const clients = [
      ["0253494D0001", -55, 42],
      ["0253494D0002", null, 7],
      ["0253494D0003", -78, 3],
    ];
    switch (parts[0]) {
      case "HELLO":
        return this._sendText("IDENT:brand=5GHOST;fw=" + SIM_STOCK_FW + ";proto=1;caps=" + SIM_STOCK_CAPS +
          ";board=A1;auth=U\n");
      case "STOP":
        this.app.tracking = null;
        this.app.stations = null;
        return;
      case "PING":
        return; // the stock firmware does not implement PING
      case "LISTAP":
        this.app.timers.push(setTimeout(() => {
          let s = "";
          aps.forEach((a, i) => (s += "AP:" + i + "|" + a.join("|") + "\n"));
          this._sendText(s + "SCAN:OK\n");
        }, 1500));
        return;
      case "RADAR": {
        // RADAR <W|S|B> <mac12> <ch>
        if (parts.length !== 4 || !/^[0-9A-Fa-f]{12}$/.test(parts[2])) return this._sendText("ERR:CMD:args\n");
        const t0 = Date.now();
        const tr = { mac: parts[2].toUpperCase(), kind: parts[1] };
        this.app.stations = null;
        this.app.tracking = tr;
        const tick = () => {
          if (this.app.tracking !== tr) return;
          const ms = Date.now() - t0;
          const silent = (ms / 500) % 9 < 1; // occasional quiet period
          const rssi = silent ? 0 : Math.round(-58 + 12 * Math.sin(ms / 4000));
          const pkts = silent ? 0 : 1 + (Math.floor(ms / 100) % 4);
          this._sendText("RADAR:" + rssi + "|" + pkts + "|" + (silent ? 300 : 80) + "\n");
          this.app.timers.push(setTimeout(tick, 100)); // ~10 Hz
        };
        this.app.timers.push(setTimeout(tick, 100));
        return;
      }
      case "STASCAN": {
        // STASCAN <bssid12> <ch> [max]
        if (parts.length < 3 || !/^[0-9A-Fa-f]{12}$/.test(parts[1])) return this._sendText("ERR:CMD:args\n");
        this.app.tracking = null;
        this.app.timers.push(setTimeout(() => {
          let s = "";
          clients.forEach((c, i) => (s += "STA:" + i + "|" + c[0] + "|" + (c[1] === null ? "-" : c[1]) + "|" + c[2] + "\n"));
          this._sendText(s + "STAT:scanned 3 clients\nSTA:OK\n");
        }, 1200));
        return;
      }
      case "":
        return;
      default:
        return this._sendText("ERR:UNKNOWN\n");
    }
  }
}

// Transport facade over a SimDevice, same interface as WebSerialTransport.
export class SimTransport {
  constructor(device) {
    this.dev = device;
  }
  async open() {
    await this.setSignals({ dtr: false, rts: false });
  }
  async write(bytes) {
    this.dev.write(bytes);
  }
  async setSignals(s) {
    this.dev.setSignals(s);
  }
  readByte(ms) {
    return this.dev.out.readByte(ms);
  }
  clear() {
    this.dev.out.clear();
  }
  onData(fn) {
    return this.dev.out.onData(fn);
  }
  async close() {}
}
