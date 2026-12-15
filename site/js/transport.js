// Byte transport for the flasher and the test console.
// WebSerialTransport wraps a Web Serial port; the flasher only needs write(), readByte(),
// clear() and setSignals(), so the simulator (sim.js) can stand in for real hardware.
// SPDX-License-Identifier: MIT

export class ByteQueue {
  constructor() {
    this.buf = [];
    this.waiters = [];
    this.listeners = new Set();
  }
  push(bytes) {
    for (const b of bytes) this.buf.push(b);
    for (const l of this.listeners) l(bytes);
    while (this.waiters.length && this.buf.length) {
      const w = this.waiters.shift();
      clearTimeout(w.timer);
      w.resolve(this.buf.shift());
    }
  }
  // Resolves with the next byte, or null after timeoutMs.
  readByte(timeoutMs) {
    if (this.buf.length) return Promise.resolve(this.buf.shift());
    return new Promise((resolve) => {
      const w = { resolve };
      w.timer = setTimeout(() => {
        const i = this.waiters.indexOf(w);
        if (i >= 0) this.waiters.splice(i, 1);
        resolve(null);
      }, timeoutMs);
      this.waiters.push(w);
    });
  }
  clear() {
    this.buf.length = 0;
  }
  onData(fn) {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }
}

export class WebSerialTransport {
  constructor(port) {
    this.port = port;
    this.queue = new ByteQueue();
    this.reading = null;
    this.reader = null;
  }

  async open(baudRate = 115200) {
    await this.port.open({ baudRate, bufferSize: 65536 });
    // Release DTR and RTS: on boards with an auto-download circuit they drive EN and the
    // download strap. Released = normal operation.
    await this.setSignals({ dtr: false, rts: false });
    this.reading = this._readLoop();
  }

  async _readLoop() {
    while (this.port.readable) {
      this.reader = this.port.readable.getReader();
      try {
        for (;;) {
          const { value, done } = await this.reader.read();
          if (done) return;
          if (value && value.length) this.queue.push(value);
        }
      } catch (e) {
        // device lost or read cancelled
        return;
      } finally {
        this.reader.releaseLock();
        this.reader = null;
      }
    }
  }

  async write(bytes) {
    const w = this.port.writable.getWriter();
    try {
      await w.write(bytes);
    } finally {
      w.releaseLock();
    }
  }

  setSignals({ dtr, rts }) {
    return this.port.setSignals({ dataTerminalReady: dtr, requestToSend: rts });
  }

  readByte(timeoutMs) {
    return this.queue.readByte(timeoutMs);
  }

  clear() {
    this.queue.clear();
  }

  onData(fn) {
    return this.queue.onData(fn);
  }

  async close() {
    try {
      if (this.reader) await this.reader.cancel();
    } catch (e) { /* ignore */ }
    try {
      await this.reading;
    } catch (e) { /* ignore */ }
    try {
      await this.port.close();
    } catch (e) { /* ignore */ }
  }
}
