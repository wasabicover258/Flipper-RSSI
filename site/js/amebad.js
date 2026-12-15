// RTL8720DN (AmebaD) UART download protocol, ported from Realtek's published upload tool
// Ameba-AIoT/ameba-arduino-d  Ameba_misc/Autoflash_patch/src/upload_image_tool.cpp (MIT).
// Line references below point into that file. Deliberate differences:
//  * the whole session stays at 115200 baud (no 0x05 speed change). Changing the baud rate in a
//    browser means reopening the port, which can toggle DTR/RTS and reset the chip mid-flash.
//    The tool itself takes this path when the speed is 115200 (set_max_speed, l. 765-783).
//  * optional read-only checksum query (0x27, l. 896-902) of the last flash sector before
//    anything is erased and after writing, to show that the UID sector was not touched.
// SPDX-License-Identifier: MIT

export const SYNC = 0x15; // l. 141
export const ACK = 0x06; // l. 140
export const FLASHLOADER_ADDR = 0x00082000; // l. 1013
export const REGIONS = [
  // l. 164-167 and 1015-1017
  { name: "km0_boot_all.bin", addr: 0x08000000, max: 0x4000 },
  { name: "km4_boot_all.bin", addr: 0x08004000, max: 0x2000 },
  { name: "km0_km4_image2.bin", addr: 0x08006000, max: 0x1f0000 - 0x6000 },
];
// Last 4 KiB sector for 2 MiB (5Ghost flasher page) and 4 MiB (boards.txt menu) flash.
export const TAIL_SECTORS = [0x1ff000, 0x3ff000];
// Nothing may ever be erased or written at or above this flash offset.
export const PROTECTED_FROM = 0x1f0000;

const SYNC_TIMEOUT_MS = 6000;
const RESP_TIMEOUT_MS = 6000;
const IDLE_READ_MS = 2000; // Windows read timeout used by the tool (l. 411)

export class FlashError extends Error {}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// Sum of little-endian 32-bit words; a partial last word only counts its real bytes (l. 619-635).
export function checksum32(data) {
  let sum = 0;
  const words = Math.floor(data.length / 4);
  for (let i = 0; i < words; i++) {
    const o = i * 4;
    sum = (sum + (data[o] | (data[o + 1] << 8) | (data[o + 2] << 16) | (data[o + 3] << 24))) >>> 0;
  }
  let tail = 0;
  for (let k = 0; k < data.length % 4; k++) tail |= data[words * 4 + k] << (8 * k);
  return (sum + (tail >>> 0)) >>> 0;
}

// 8-bit checksum seeded with 0xFF (l. 593-598)
export function checksum8(buf, len) {
  let r = 0xff;
  for (let i = 0; i < len; i++) r = (r + buf[i]) & 0xff;
  return r;
}

export function padTo1k(data) {
  const n = Math.ceil(data.length / 1024) * 1024;
  const out = new Uint8Array(n).fill(0xff);
  out.set(data);
  return out;
}

// 1032-byte packet: 0x02, seq, ~seq, addr (LE32), 1024 data bytes, checksum8 (l. 685-694)
export function buildPacket(seq, addr, chunk1k) {
  const p = new Uint8Array(1032);
  p[0] = 0x02;
  p[1] = seq & 0xff;
  p[2] = ~seq & 0xff;
  new DataView(p.buffer).setUint32(3, addr >>> 0, true);
  p.set(chunk1k, 7);
  p[1031] = checksum8(p, 1031);
  return p;
}

// 0x17 erase: the tool writes addr (LE32) at [1] and then the sector count (LE32) at [4],
// overlapping the address' top byte, and sends 6 bytes (l. 740-745).
export function buildErase(addr, size) {
  const b = new Uint8Array(8);
  const dv = new DataView(b.buffer);
  b[0] = 0x17;
  dv.setUint32(1, addr >>> 0, true);
  dv.setUint32(4, Math.ceil(size / 4096), true);
  return b.slice(0, 6);
}

// 0x27 checksum query: offset (LE32) at [1], size (LE32) at [4], 7 bytes sent (l. 896-902).
export function buildVerify(offset, size) {
  const b = new Uint8Array(8);
  const dv = new DataView(b.buffer);
  b[0] = 0x27;
  dv.setUint32(1, offset >>> 0, true);
  dv.setUint32(4, size >>> 0, true);
  return b.slice(0, 7);
}

export function validateImages(images) {
  if (images.length !== REGIONS.length) throw new FlashError("Genau drei Images erwartet");
  REGIONS.forEach((r, i) => {
    const img = images[i];
    if (!img || !img.data || img.data.length === 0) throw new FlashError(r.name + " fehlt oder ist leer");
    if (img.data.length > r.max) throw new FlashError(r.name + " ist zu gross");
    const off = r.addr - 0x08000000;
    const eraseEnd = off + Math.ceil(img.data.length / 4096) * 4096;
    if (eraseEnd > PROTECTED_FROM) throw new FlashError(r.name + " wuerde den geschuetzten Endbereich erreichen");
    if (i + 1 < REGIONS.length && eraseEnd > REGIONS[i + 1].addr - 0x08000000)
      throw new FlashError(r.name + " ueberlappt den naechsten Bereich");
  });
}

export class AmebaDFlasher {
  // t: transport with write(), readByte(ms), clear(), setSignals({dtr, rts})
  // log(text), progress(fraction 0..1, label)
  constructor(t, { log = () => {}, progress = () => {} } = {}) {
    this.t = t;
    this.log = log;
    this.progress = progress;
  }

  // set_DTR_RTS / reset_method (l. 195-260): RTS asserted = EN low (reset),
  // DTR asserted = LOG_TX/BURN low (download strap).
  async enterDownloadMode() {
    await this.t.setSignals({ dtr: false, rts: true });
    await sleep(500);
    await this.t.setSignals({ dtr: true, rts: false });
    await sleep(200);
    await this.t.setSignals({ dtr: false, rts: false });
    await sleep(500);
  }

  async resetToApp() {
    await this.t.setSignals({ dtr: false, rts: true });
    await sleep(500);
    await this.t.setSignals({ dtr: false, rts: false });
  }

  // wait_sync_char (l. 311-342): with n > 1, other bytes before the first sync are skipped
  // (boot log); otherwise any other byte is an error.
  async waitSync(n, what) {
    let left = n;
    const end = Date.now() + SYNC_TIMEOUT_MS;
    while (left > 0) {
      const b = await this.t.readByte(Math.max(1, end - Date.now()));
      if (b === null) throw new FlashError("Keine Antwort vom Board (" + what + ")");
      if (b !== SYNC) {
        if (left === n && n > 1) continue;
        throw new FlashError("Unerwartetes Byte 0x" + b.toString(16) + " (" + what + ")");
      }
      left--;
    }
  }

  // send_cmd (l. 515-547): wait for a sync first (except 0x07), then expect ACK; SYNC bytes are skipped.
  async sendCmd(bytes, what) {
    if (bytes[0] !== 0x07) await this.waitSync(1, what);
    await this.t.write(bytes);
    const end = Date.now() + RESP_TIMEOUT_MS;
    for (;;) {
      const b = await this.t.readByte(Math.max(1, end - Date.now()));
      if (b === null) throw new FlashError("Keine Bestaetigung (" + what + ")");
      if (b === ACK) return;
      if (b === SYNC) continue;
      throw new FlashError("Fehlerantwort 0x" + b.toString(16) + " (" + what + ")");
    }
  }

  // flush_rs232 (l. 493-512): read until a sync byte or silence, then discard everything.
  async flush() {
    for (let i = 0; i < 300; i++) {
      const b = await this.t.readByte(IDLE_READ_MS);
      if (b === null || b === SYNC) break;
      if (i === 299) throw new FlashError("Board sendet nur Datenmuell - ist es im Download-Modus?");
    }
    this.t.clear();
  }

  // set_max_speed at 115200 (l. 765-783)
  async ready115200(what) {
    await this.sendCmd(Uint8Array.of(0x07), what);
    await this.waitSync(1, what);
  }

  // write_block (l. 673-716)
  async writeBlock(seqRef, addr, data, label, base, span) {
    const padded = padTo1k(data);
    const n = padded.length / 1024;
    await this.waitSync(1, label);
    for (let i = 0; i < n; i++) {
      const pkt = buildPacket(seqRef.v, addr + i * 1024, padded.subarray(i * 1024, (i + 1) * 1024));
      seqRef.v = (seqRef.v + 1) & 0xff;
      await this.t.write(pkt);
      const b = await this.t.readByte(RESP_TIMEOUT_MS);
      if (b !== ACK)
        throw new FlashError(label + ": Block " + (i + 1) + "/" + n + " nicht bestaetigt (" + (b === null ? "Timeout" : "0x" + b.toString(16)) + ")");
      if (span) this.progress(base + (span * (i + 1)) / n, label);
    }
  }

  // verify_cmd (l. 549-591): skip a leading sync, expect 0x27 then 4 checksum bytes (LE).
  async querySum(offset, size, what) {
    await this.waitSync(1, what);
    await this.t.write(buildVerify(offset, size));
    const got = [];
    const end = Date.now() + RESP_TIMEOUT_MS;
    while (got.length < 5) {
      const b = await this.t.readByte(Math.max(1, end - Date.now()));
      if (b === null) throw new FlashError("Keine Pruefsumme erhalten (" + what + ")");
      if (got.length === 0 && b === SYNC) continue;
      if (got.length === 0 && b !== 0x27) throw new FlashError("Unerwartete Antwort 0x" + b.toString(16) + " (" + what + ")");
      got.push(b);
    }
    return (got[1] | (got[2] << 8) | (got[3] << 16) | (got[4] << 24)) >>> 0;
  }

  async tailSums(what) {
    const out = [];
    for (const off of TAIL_SECTORS) out.push(await this.querySum(off, 0x1000, what));
    return out;
  }

  // program_spi_flash (l. 787-912) at 115200, plus the tail-sector check.
  // images: [{data: Uint8Array}] in REGIONS order; flashloader: Uint8Array
  async flash(images, flashloader, { autoMode = true, checkTail = true } = {}) {
    validateImages(images);
    if (!flashloader || flashloader.length === 0 || flashloader.length > 8192) throw new FlashError("Flashloader fehlt/ungueltig");
    const total = images.reduce((s, i) => s + i.data.length, 0);
    const result = { erased: false, tailBefore: null, tailAfter: null, verified: false };

    if (autoMode) {
      this.log("Download-Modus per DTR/RTS ...");
      await this.enterDownloadMode();
    }
    this.progress(0, "Verbinde");
    this.log("Warte auf das Board im Download-Modus ...");
    await this.flush();
    await this.waitSync(2, "Download-Modus");
    this.log("Board im Download-Modus erkannt.");
    await this.ready115200("Initialisierung");

    this.log("Lade Flashloader in den RAM (0x" + FLASHLOADER_ADDR.toString(16) + ") ...");
    const seq = { v: 1 };
    await this.writeBlock(seq, FLASHLOADER_ADDR, flashloader, "Flashloader", 0, 0);
    await this.sendCmd(Uint8Array.of(0x04), "Flashloader starten");
    await this.waitSync(2, "Flashloader");
    await this.sendCmd(Uint8Array.of(0x26, 0x01, 0x01, 0x00), "Flash-Vorbereitung");
    this.log("Flashloader laeuft.");

    if (checkTail) {
      result.tailBefore = await this.tailSums("UID-Sektor vorher");
      this.log("Pruefsumme letzter Sektor (2 MB / 4 MB) vorher: " + result.tailBefore.map(hex).join(" / "));
    }

    for (let i = 0; i < REGIONS.length; i++) {
      const r = REGIONS[i];
      const sectors = Math.ceil(images[i].data.length / 4096);
      this.log("Loesche " + r.name + ": 0x" + (r.addr - 0x08000000).toString(16) + ", " + sectors + " x 4 KB");
      result.erased = true;
      this.erased = true; // visible to the caller even if a later step throws
      await this.sendCmd(buildErase(r.addr, images[i].data.length), "Loeschen " + r.name);
    }
    await this.waitSync(1, "nach dem Loeschen");
    await this.ready115200("vor dem Schreiben");

    seq.v = 1;
    let done = 0;
    for (let i = 0; i < REGIONS.length; i++) {
      const r = REGIONS[i];
      const len = images[i].data.length;
      this.log("Schreibe " + r.name + " (" + len + " Byte) ...");
      await this.writeBlock(seq, r.addr, images[i].data, r.name, (0.95 * done) / total, (0.95 * len) / total);
      done += len;
    }
    await this.sendCmd(Uint8Array.of(0x04), "Schreiben abschliessen");
    await this.flush();
    await this.waitSync(1, "Pruefung");

    for (let i = 0; i < REGIONS.length; i++) {
      const r = REGIONS[i];
      const want = checksum32(images[i].data);
      const got = await this.querySum(r.addr - 0x08000000, images[i].data.length, "Pruefung " + r.name);
      if (got !== want) throw new FlashError("Pruefsumme " + r.name + " falsch: " + hex(got) + " statt " + hex(want));
      this.log("Pruefsumme " + r.name + " OK (" + hex(got) + ")");
    }
    result.verified = true;

    if (checkTail) {
      result.tailAfter = await this.tailSums("UID-Sektor nachher");
      const same = result.tailAfter.every((v, k) => v === result.tailBefore[k]);
      this.log("Pruefsumme letzter Sektor nachher: " + result.tailAfter.map(hex).join(" / ") + (same ? "  -> unveraendert" : "  -> VERAENDERT"));
      result.tailUnchanged = same;
    }
    this.progress(1, "Fertig");
    if (autoMode) {
      this.log("Neustart per RTS ...");
      await this.resetToApp();
    }
    return result;
  }
}

export function hex(v) {
  return "0x" + (v >>> 0).toString(16).padStart(8, "0");
}
