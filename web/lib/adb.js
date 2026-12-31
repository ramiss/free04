// SPDX-License-Identifier: AGPL-3.0-or-later
// A small ADB client over a WebUSB device: shell commands and file upload. The O4's adbd asks for
// no key; a unit that does is refused rather than answered.
const enc = new TextEncoder(), dec = new TextDecoder();
const id = (s) => (s.charCodeAt(0) | (s.charCodeAt(1) << 8) | (s.charCodeAt(2) << 16) | (s.charCodeAt(3) << 24)) >>> 0;
const CNXN = id("CNXN"), AUTH = id("AUTH"), OPEN = id("OPEN"), OKAY = id("OKAY"), WRTE = id("WRTE"), CLSE = id("CLSE");
const NAMES = new Map([[CNXN, "CNXN"], [AUTH, "AUTH"], [OPEN, "OPEN"], [OKAY, "OKAY"], [WRTE, "WRTE"], [CLSE, "CLSE"]]);

export function findAdbInterface(device) {
  for (const i of device.configuration?.interfaces ?? []) for (const a of i.alternates)
    if (a.interfaceClass === 0xff && a.interfaceSubclass === 0x42 && a.interfaceProtocol === 1) {
      const ep = (d) => a.endpoints.find((e) => e.type === "bulk" && e.direction === d);
      if (ep("in") && ep("out")) return { number: i.interfaceNumber, epIn: ep("in"), epOut: ep("out").endpointNumber };
    }
  return null;
}

export const withTimeout = (p, ms, what) => {
  let t;
  return Promise.race([p, new Promise((_, no) => { t = setTimeout(() => no(new Error(`${what}: no answer after ${ms / 1000} s`)), ms); })]).finally(() => clearTimeout(t));
};

export class Adb {
  #dev; #if; #next = 1; #buf = new Uint8Array(0); #streams = new Map(); #max = 4096; #dead = null; #tx = Promise.resolve();
  static async open(device) {
    const a = new Adb();
    a.#dev = device; a.#if = findAdbInterface(device);
    if (!a.#if) throw new Error("the unit shows no ADB interface");
    await device.claimInterface(a.#if.number);
    try {
      await a.#send(CNXN, 0x01000000, 65536, enc.encode("host::free04\0"));
      await withTimeout((async () => {
        for (;;) {
          const m = await a.#recv();           // answers of an earlier session may come first
          if (m.cmd === AUTH) throw new Error("the unit asks for an ADB key; not supported");
          if (m.cmd === CNXN) { a.#max = Math.min(m.arg1, 65536); return; }
        }
      })(), 8000, "ADB");
    } catch (e) { await device.releaseInterface(a.#if.number).catch(() => {}); throw e; }
    a.#pump();
    return a;
  }
  #send(cmd, arg0, arg1, data = new Uint8Array(0)) {
    const h = new DataView(new ArrayBuffer(24));
    [cmd, arg0, arg1, data.length, data.reduce((s, b) => (s + b) >>> 0, 0), (cmd ^ 0xffffffff) >>> 0].forEach((v, i) => h.setUint32(i * 4, v, true));
    // header and data must stay together when streams overlap
    const job = this.#tx.then(async () => {
      await this.#dev.transferOut(this.#if.epOut, h.buffer);
      if (data.length) await this.#dev.transferOut(this.#if.epOut, data);
    });
    this.#tx = job.catch(() => {});
    return job;
  }
  async #read(n) {
    while (this.#buf.length < n) {
      // ask for no more than is due, in whole packets: a block of exactly n packets has no short
      // packet after it, so a larger read would wait forever
      const { endpointNumber, packetSize } = this.#if.epIn, due = Math.ceil((n - this.#buf.length) / packetSize) * packetSize;
      const r = await this.#dev.transferIn(endpointNumber, due);
      if (r.status === "stall") { await this.#dev.clearHalt("in", endpointNumber); continue; }
      const add = new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength), b = new Uint8Array(this.#buf.length + add.length);
      b.set(this.#buf); b.set(add, this.#buf.length); this.#buf = b;
    }
    const out = this.#buf.slice(0, n); this.#buf = this.#buf.slice(n); return out;
  }
  async #recv() {
    for (;;) {
      const h = await this.#read(24), v = new DataView(h.buffer), cmd = v.getUint32(0, true), len = v.getUint32(12, true);
      if (!NAMES.has(cmd) || (cmd ^ v.getUint32(20, true)) >>> 0 !== 0xffffffff || len > 1 << 20) throw new Error("ADB is out of step; replug the USB cable");
      return { cmd, arg0: v.getUint32(4, true), arg1: v.getUint32(8, true), data: len ? await this.#read(len) : new Uint8Array(0) };
    }
  }
  async #pump() {
    try {
      for (;;) {
        const m = await this.#recv(), s = this.#streams.get(m.arg1);
        if (m.cmd === WRTE) { await this.#send(OKAY, m.arg1, m.arg0); s?.onData(m.data); }
        else if (m.cmd === OKAY) { if (s) { s.remote = m.arg0; s.ready?.(); } }
        else if (m.cmd === CLSE && s) { this.#streams.delete(m.arg1); s.closed = true; s.ready?.(); s.onClose(); }
      }
    } catch (e) {
      this.#dead = e;
      for (const s of this.#streams.values()) { s.closed = true; s.error = e; s.ready?.(); s.onClose(); }
      this.#streams.clear();
    }
  }
  /** Opens a service, writes `input`, returns all output bytes when it closes. Gives up after `ms` in which nothing came or went. */
  async #service(name, input, ms) {
    if (this.#dead) throw this.#dead;
    const local = this.#next++, parts = [], s = { remote: 0, closed: false, onData: (d) => { parts.push(d); moved = Date.now(); } };
    let moved = Date.now(), timer;
    const done = new Promise((ok) => { s.onClose = ok; });
    this.#streams.set(local, s);
    const run = async () => {
      const step = async (send) => { const ack = new Promise((ok) => { s.ready = ok; }); await send(); if (!s.closed) await ack; moved = Date.now(); };
      await step(() => this.#send(OPEN, local, 0, enc.encode(name + "\0")));
      if (!s.remote) throw s.error ?? new Error(`the unit refused "${name.slice(0, 40)}"`);
      for (let i = 0; i < (input?.length ?? 0); i += this.#max) {
        if (s.closed) break;
        await step(() => this.#send(WRTE, local, s.remote, input.subarray(i, i + this.#max)));
      }
      await done;
      if (s.error) throw s.error;
    };
    const silent = new Promise((_, no) => { timer = setInterval(() => { if (Date.now() - moved > ms) no(new Error(`${name.slice(0, 40)}: no answer after ${ms / 1000} s`)); }, 250); });
    try { await Promise.race([run(), silent]); }
    catch (e) { if (!s.closed && !this.#dead) await this.#send(CLSE, local, s.remote).catch(() => {}); throw e; }
    finally { clearInterval(timer); this.#streams.delete(local); }
    const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
    let o = 0; for (const p of parts) { out.set(p, o); o += p.length; }
    return out;
  }
  /** Runs a shell command; {code, out} with stderr mixed into out. */
  async exec(cmd, ms = 20000) {
    const out = dec.decode(await this.#service(`shell:(${cmd}\n) 2>&1; echo "@@rc=$?"`, null, ms)).replace(/\r\n/g, "\n"), m = out.match(/@@rc=(\d+)\s*$/);
    if (!m) throw new Error("the command was cut off: " + out.slice(-200));
    return { code: +m[1], out: out.slice(0, m.index) };
  }
  /** Writes a file (sync protocol). */
  async push(path, bytes, mode = 0o600) {
    const le = (n) => [n & 255, (n >> 8) & 255, (n >> 16) & 255, (n >>> 24) & 255], chunks = [];
    const target = enc.encode(`${path},${0o100000 | mode}`);
    chunks.push(...[enc.encode("SEND"), le(target.length), target]);
    for (let i = 0; i < bytes.length; i += 65536) { const c = bytes.subarray(i, i + 65536); chunks.push(enc.encode("DATA"), le(c.length), c); }
    chunks.push(enc.encode("DONE"), le(Math.floor(Date.now() / 1000)), enc.encode("QUIT"), le(0));
    const all = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0)); let o = 0;
    for (const c of chunks) { all.set(c, o); o += c.length; }
    const r = await this.#service("sync:", all, 60000);
    if (dec.decode(r.subarray(0, 4)) !== "OKAY") throw new Error(`upload of ${path} failed: ${dec.decode(r.subarray(8)) || "no answer"}`);
  }
  async close() { await this.#dev.releaseInterface(this.#if.number).catch(() => {}); this.#dead ??= new Error("closed"); }
}
