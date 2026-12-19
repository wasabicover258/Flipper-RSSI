// Runs the web flasher (site/js/amebad.js) against the protocol simulator (site/js/sim.js)
// with the real images from dist/firmware. Checks the result byte for byte and that nothing
// outside the three image regions was erased or written. Usage: node tools/test_webflasher.mjs
// SPDX-License-Identifier: MIT
import { readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { dirname, join } from "node:path";
import {
  AmebaDFlasher, REGIONS, checksum32, buildErase, buildVerify, buildPacket, checksum8, validateImages,
} from "../site/js/amebad.js";
import { SimDevice, SimTransport, SIM_FW, SIM_STOCK_FW } from "../site/js/sim.js";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
// firmware version: single source is src/firmware/config.h
const FW_VERSION = readFileSync(join(root, "src", "firmware", "config.h"), "utf8").match(/WRF_FW_VERSION\s+"([^"]+)"/)[1];
const fw = (n) => new Uint8Array(readFileSync(join(root, "dist", "firmware", "wrf_bw16-" + FW_VERSION + "-" + n)));
const images = REGIONS.map((r) => ({ data: fw(r.name) }));
const loader = fw("imgtool_flashloader_amebad.bin");

let pass = 0, fail = 0;
const check = (cond, name) => {
  if (cond) pass++;
  else { fail++; console.log("FAIL: " + name); }
};

async function run(faults, opts = {}) {
  const dev = new SimDevice({ idleSyncMs: 60, faults });
  const before = dev.flash.slice();
  const t = new SimTransport(dev);
  await t.open();
  const log = [];
  const f = new AmebaDFlasher(t, { log: (s) => log.push(s) });
  let res = null, err = null;
  try {
    res = await f.flash(images, loader, opts);
  } catch (e) {
    err = e;
  }
  dev.stop();
  return { dev, before, res, err, log };
}

// --- packet encoding (against the byte layout in upload_image_tool.cpp)
{
  const e = buildErase(0x08006000, 675840);
  check(e.length === 6 && e[0] === 0x17 && e[1] === 0x00 && e[2] === 0x60 && e[3] === 0x00 && e[4] === 165 && e[5] === 0, "erase layout");
  const v = buildVerify(0x1ff000, 0x1000);
  check(v.length === 7 && v[0] === 0x27 && v[1] === 0 && v[2] === 0xf0 && v[3] === 0x1f && v[4] === 0x00 && v[5] === 0x10 && v[6] === 0, "verify layout");
  const p = buildPacket(0xff, 0x08000400, new Uint8Array(1024).fill(0xab));
  check(p.length === 1032 && p[1] === 0xff && p[2] === 0x00 && p[3] === 0x00 && p[4] === 0x04 && p[6] === 0x08 && p[1031] === checksum8(p, 1031), "packet layout");
  check(checksum32(Uint8Array.of(1, 0, 0, 0, 2, 0, 0, 0, 3)) === 6, "checksum32 with tail");
  check(checksum32(Uint8Array.of(0xff, 0xff, 0xff, 0xff, 1, 0, 0, 0)) === 0, "checksum32 wraps");
  let threw = false;
  try { validateImages([{ data: new Uint8Array(0x5000) }, images[1], images[2]]); } catch (e) { threw = true; }
  check(threw, "oversized boot image rejected");
  threw = false;
  try { validateImages([images[0], images[1], { data: new Uint8Array(0x1f0000) }]); } catch (e) { threw = true; }
  check(threw, "app reaching protected tail rejected");
}

// --- 1. normal run
{
  const { dev, before, res, err, log } = await run({});
  check(!err, "flash succeeds" + (err ? ": " + err.message : ""));
  check(res && res.verified, "checksums verified");
  check(res && res.tailUnchanged === true, "tail sectors reported unchanged");
  const allowed = [];
  REGIONS.forEach((r, i) => {
    const off = r.addr - 0x08000000;
    const end = off + Math.ceil(images[i].data.length / 4096) * 4096;
    allowed.push([off, end]);
    const got = dev.flash.subarray(off, off + images[i].data.length);
    check(Buffer.compare(Buffer.from(got), Buffer.from(images[i].data)) === 0, r.name + " written byte for byte");
  });
  const inAllowed = (o) => allowed.some(([a, b]) => o >= a && o < b);
  let outside = 0;
  for (let o = 0; o < dev.flash.length; o++) if (!inAllowed(o) && dev.flash[o] !== before[o]) outside++;
  check(outside === 0, "no byte changed outside the three regions (" + outside + ")");
  check(dev.erases.length === 3, "exactly three erase commands");
  check(dev.erases.every((e) => e.off + e.size <= 0x1f0000), "no erase in the protected tail");
  check(dev.writes.every((w) => inAllowed(w.off)), "all writes inside erased regions");
  check(Buffer.compare(Buffer.from(dev.flash.subarray(0x1ff000, 0x200000)), Buffer.from(before.subarray(0x1ff000, 0x200000))) === 0, "UID sector 2 MB intact");
  check(Buffer.compare(Buffer.from(dev.ram.subarray(0x82000, 0x82000 + loader.length)), Buffer.from(loader)) === 0, "flashloader in RAM");
  check(dev.mode === "app", "device rebooted into the app");
  console.log("  normal run: " + log.length + " log lines, " + dev.writes.length + " packets");
}

// --- 2. tail query refused -> abort BEFORE any erase
{
  const { dev, err } = await run({ refuseTailQuery: true });
  check(err && /[Cc]hecksum|answer/.test(err.message), "refused tail query aborts");
  check(dev.erases.length === 0 && dev.writes.length === 0, "nothing erased or written after refused tail query");
}

// --- 3. corrupted write is caught by verification
{
  const { err } = await run({ corruptWriteAt: 0x6000 + 1024 * 10 });
  check(err && /Checksum km0_km4_image2\.bin wrong/.test(err.message), "corrupted write detected");
}

// --- 4. NAK on a packet stops the run
{
  const { dev, err } = await run({ nakPacket: 7 });
  check(err && /not acknowledged/.test(err.message), "rejected packet stops the run");
  check(dev.writes.length === 6, "no packet sent after the rejected one was accepted");
}

// --- 5. manual download mode without the strap: no answer -> clear error, nothing touched
{
  const { dev, err } = await run({}, { autoMode: false });
  check(err && /No answer|download mode/.test(err.message), "no download mode -> error");
  check(dev.erases.length === 0, "nothing erased without download mode");
}

// --- 6. demo firmware in the simulator: same version as config.h, station lines follow the protocol
{
  check(SIM_FW === FW_VERSION, "simulator version matches config.h (" + SIM_FW + " / " + FW_VERSION + ")");
  const dev = new SimDevice({ idleSyncMs: 60 });
  const t = new SimTransport(dev);
  let text = "";
  t.onData((b) => (text += String.fromCharCode(...b)));
  const cmd = (s) => dev.write(Uint8Array.from(s + "\n", (c) => c.charCodeAt(0)));
  cmd("HELLO");
  cmd("STA_START 02:11:22:33:44:02 44");
  await new Promise((r) => setTimeout(r, 5600));
  cmd("STA_STOP");
  await new Promise((r) => setTimeout(r, 50));
  dev.stop();
  const lines = text.split("\n");
  check(lines.some((l) => /^IDENT:.*fw=/.test(l) && l.includes("sta_scan")), "IDENT announces sta_scan");
  const stas = lines.filter((l) => l.startsWith("STAS:") && l !== "STAS:END");
  check(stas.length >= 4 && stas.every((l) => /^STAS:02:11:22:33:44:02\|44\|\d+\|\d+\|\d+\|\d+\|\d+$/.test(l)), "STAS lines well formed");
  const sta2 = lines.filter((l) => l.startsWith("STA2:"));
  const ok = (l) => {
    const p = l.slice(5).split("|");
    if (p.length !== 8 || !/^02:53:49:4D:00:0\d$/.test(p[0])) return false; // synthetic SIM MACs only
    if (!/^[DRAUPL]+$/.test(p[1]) || !p[1].includes(p[2])) return false;
    if ((p[3] === "-") !== (p[4] === "-")) return false;
    return parseInt(p[5], 10) > 0 && parseInt(p[7], 10) <= parseInt(p[6], 10);
  };
  check(sta2.length > 0 && sta2.every(ok), "STA2 lines follow the field rules (" + sta2.filter((l) => !ok(l)).join(" ; ") + ")");
  check(lines.filter((l) => l === "STAS:END").length === 1, "STA_STOP ends with exactly one STAS:END");
}

// --- 7. beep mapping in the page = the Flipper app's tables; station search in the simulator
{
  const { beepTone } = await import("../site/js/beep.js");
  const c = readFileSync(join(root, "src", "fap", "beep.c"), "utf8");
  const js = readFileSync(join(root, "site", "js", "beep.js"), "utf8");
  const tables = (src) => [...src.matchAll(/\{\s*(\d+(?:,\s*\d+){12})\s*\}|\[\s*(\d+(?:,\s*\d+){12})\s*\]/g)].map((m) => (m[1] || m[2]).replace(/\s/g, ""));
  check(JSON.stringify(tables(c)) === JSON.stringify(tables(js)) && tables(c).length === 2, "beep tables match src/fap/beep.c");
  check(beepTone(0) === null && beepTone(-121) === null && beepTone(NaN) === null, "invalid RSSI gives no beep");
  const lo = beepTone(-95), hi = beepTone(-35);
  check(lo.freq === 440 && lo.period === 1200 && hi.freq === 1960 && hi.period === 90, "beep range 440 Hz/1.2 s .. 1960 Hz/90 ms");
  let mono = true;
  for (let r = -95; r < -35; r++) {
    const a = beepTone(r), b = beepTone(r + 1);
    if (b.freq < a.freq || b.period > a.period || a.on >= a.period) mono = false;
  }
  check(mono, "closer = higher and never slower");
  const dev = new SimDevice({ idleSyncMs: 60 });
  const t = new SimTransport(dev);
  let text = "";
  t.onData((b) => (text += String.fromCharCode(...b)));
  const tx = (cmd) => dev.write(Uint8Array.from(cmd + "\n", (ch) => ch.charCodeAt(0)));
  tx("RSSI_START 02:53:49:4D:00:01 44");
  await new Promise((r) => setTimeout(r, 1800));
  tx("RSSI_STOP");
  await new Promise((r) => setTimeout(r, 50));
  dev.stop();
  const lines = text.split("\n");
  const rs = lines.filter((l) => l.startsWith("RSSI:02:53:49:4D:00:01|44|"));
  check(rs.length >= 2 && lines.includes("RSSI:END"), "simulator streams RSSI for a station MAC");
}

// --- 8. stock 5Ghost firmware simulation: IDENT proto=1 caps R, AP:, RADAR, STASCAN
{
  const dev = new SimDevice({ idleSyncMs: 60, fw: "stock" });
  const t = new SimTransport(dev);
  let text = "";
  t.onData((b) => (text += String.fromCharCode(...b)));
  const cmd = (s) => dev.write(Uint8Array.from(s + "\n", (c) => c.charCodeAt(0)));

  cmd("HELLO");
  cmd("LISTAP");
  await new Promise((r) => setTimeout(r, 1700));
  cmd("STASCAN 021122334402 44 8");
  await new Promise((r) => setTimeout(r, 1400));
  cmd("RADAR S 0253494D0001 44");
  await new Promise((r) => setTimeout(r, 1000));
  cmd("STOP");
  await new Promise((r) => setTimeout(r, 50));
  dev.stop();
  const lines = text.split("\n");

  check(lines.some((l) => /^IDENT:brand=5GHOST;fw=/.test(l) && /proto=1/.test(l) && /caps=\w*R/.test(l)),
    "stock IDENT: proto=1 and caps includes R (" + SIM_STOCK_FW + ")");
  const aps = lines.filter((l) => /^AP:\d+\|/.test(l));
  check(aps.length >= 4 && lines.includes("SCAN:OK"), "stock LISTAP returns AP: lines then SCAN:OK");
  check(aps.every((l) => !l.startsWith("AP2:")), "stock AP lines are AP: (not percent-encoded AP2:)");
  const stas = lines.filter((l) => /^STA:\d+\|[0-9A-Fa-f]{12}\|(-?\d+|-)\|\d+$/.test(l));
  check(stas.length >= 3 && lines.includes("STA:OK"), "stock STASCAN returns STA: rows then STA:OK");
  const radar = lines.filter((l) => /^RADAR:-?\d+\|\d+\|\d+$/.test(l));
  check(radar.length >= 5, "stock RADAR streams RADAR:<rssi>|<pkts>|<age> (" + radar.length + " lines)");
}

console.log(pass + " passed, " + fail + " failed");
process.exit(fail ? 1 : 0);
