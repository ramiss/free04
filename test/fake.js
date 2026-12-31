// SPDX-License-Identifier: AGPL-3.0-or-later
// A stand-in for an O4 on WebUSB: answers the version query, takes shell lines, speaks enough ADB.
import { frame } from "../core/duml.js";
const enc = new TextEncoder(), dec = new TextDecoder(), u32 = (s) => new DataView(enc.encode(s).buffer).getUint32(0, true);
export class FakeUnit {
  opened = false; busy = 0; lines = []; files = new Map(); #adb = false; #in = new Map(); #wait = new Map(); #head = null; #run = new Map(); #sync = new Map(); #out = new Map(); #installed = false;
  constructor({ id = "za530", product = "e3t_za530", external = "01.00.05.00", build = "10.00.18.08", answers = "10.0.18.8" } = {}) { Object.assign(this, { id, answers, product, external, build }); }
  get configuration() {
    const itf = (n, sub, proto, i, o) => ({ interfaceNumber: n, alternates: [{ interfaceClass: 255, interfaceSubclass: sub, interfaceProtocol: proto, endpoints: [{ type: "bulk", direction: "in", endpointNumber: i, packetSize: 512 }, { type: "bulk", direction: "out", endpointNumber: o }] }] });
    return { interfaces: [itf(4, 0x43, 1, 5, 4), ...(this.#adb ? [itf(7, 0x42, 1, 8, 7)] : [])] };
  }
  async open() { this.opened = true; } async close() { this.opened = false; for (const w of this.#wait.values()) w.no(new Error("closed")); this.#wait.clear(); }
  async claimInterface() {} async releaseInterface() {}
  #push(ep, bytes) { const w = this.#wait.get(ep); if (w) { this.#wait.delete(ep); w.ok(bytes); } else this.#in.set(ep, [...(this.#in.get(ep) ?? []), bytes]); }
  // as on real USB: a read ends when it is full or after a short packet, not at the end of a full block
  async transferIn(ep, n) {
    if (!(n > 0) || n % 512) throw new Error(`a read of ${n} bytes can overflow`);
    let got = new Uint8Array(0);
    for (;;) {
      const q = this.#in.get(ep), b = q?.length ? q.shift() : await new Promise((ok, no) => this.#wait.set(ep, { ok, no })), use = b.subarray(0, n - got.length);
      if (use.length < b.length) this.#in.set(ep, [b.subarray(use.length), ...(this.#in.get(ep) ?? [])]);
      const all = new Uint8Array(got.length + use.length); all.set(got); all.set(use, got.length); got = all;
      if (got.length === n || use.length % 512) return { status: "ok", data: new DataView(got.buffer) };
    }
  }
  async transferOut(ep, data) { const b = new Uint8Array(data.buffer ?? data, data.byteOffset ?? 0, data.byteLength); if (ep === 4) this.#duml(b); else this.#adbIn(b); return { status: "ok" }; }
  #duml(b) {
    if (b[4] === 0x0a) { const line = dec.decode(b.subarray(19, b.length - 3)); const busy = this.busy > 0 && this.busy--;
      this.#push(5, frame([0x1d, 0x0a, b[6], b[7], 0xc0, 0x19, 0x31, busy ? 0xd7 : 0])); if (!busy) { this.lines.push(line); this.#shell(line); } return; }
    if (b[5] === 0x48 && b[10] === 1) { const v = this.answers.split(".").map(Number).reverse(); this.#push(5, frame([0x48, 0x2a, b[6], b[7], 0xc0, 0, 1, 0, 0x12, ...enc.encode(`${this.id.toUpperCase()} AC Ver.0`.padEnd(16, "\0")), ...v, ...v, 1, 0, 0, 0xc0, 0])); }
  }
  #shell(l) {
    if (!/^\(.*\)$/s.test(l)) throw new Error("this line would run twice on a real unit");
    if (l.includes(",adb)")) { this.#adb = true; return; }
    const m = l.match(/echo (\w+)>\S+\/run\/stage/); if (m) { this.#run.set("stage", m[1]); return; }
    const c = l.match(/ctl\.sh (\w+) (\S+)/); if (!c) return;
    const a = { commit: () => { this.#installed = true; return "installed\nrc=0\n"; }, status: () => "enabled=0\nfails=0\nmod=a on running\nrc=0\n" }[c[2]];
    this.#run.set(`ctl.${c[1]}`, a ? a() : `unknown command '${c[2]}'\nrc=1\n`);
  }
  #exec(cmd) {
    if (cmd.includes("full blocks")) return "x".repeat(8192) + "@@rc=0\n";
    if (cmd.includes("id -u")) return `0\n${this.product}\n${this.external}\n${this.build}\n@@rc=0\n`;
    if (cmd.includes("run/stage")) return `${this.#run.get("stage") ?? ""}\n@@rc=0\n`;
    const m = cmd.match(/cat \S+\/run\/(ctl\.\w+)/); if (m) return `${this.#run.get(m[1]) ?? ""}@@rc=0\n`;
    if (cmd.includes("free04/ctl.sh ]")) return `@@rc=${this.#installed ? 0 : 1}\n`;
    return `@@rc=${cmd.includes("o4mod") ? 1 : 0}\n`;
  }
  #tx(cmd, a, b, d = new Uint8Array(0)) { const h = new DataView(new ArrayBuffer(24)); [u32(cmd), a, b, d.length, 0, ~u32(cmd) >>> 0].forEach((v, i) => h.setUint32(i * 4, v, true)); this.#push(8, new Uint8Array(h.buffer)); if (d.length) this.#push(8, d); }
  // one block, then nothing until the host has confirmed it
  #more(a) { const d = this.#out.get(a); if (!d) return; if (d.length) { this.#out.set(a, d.subarray(4096)); this.#tx("WRTE", 9, a, d.subarray(0, 4096)); } else { this.#out.delete(a); this.#tx("CLSE", 9, a); } }
  #adbIn(b) {
    if (!this.#head) { const v = new DataView(b.buffer, b.byteOffset); this.#head = { cmd: dec.decode(b.subarray(0, 4)), a: v.getUint32(4, true), b: v.getUint32(8, true), n: v.getUint32(12, true) }; if (this.#head.n) return; b = new Uint8Array(0); }
    const h = this.#head; this.#head = null;
    if (h.cmd === "CNXN") this.#tx("CNXN", 0x01000000, 4096, enc.encode("device::"));
    else if (h.cmd === "OPEN") {
      this.#tx("OKAY", 9, h.a); const s = dec.decode(b);
      if (s.startsWith("shell:")) { this.#out.set(h.a, enc.encode(this.#exec(s))); this.#more(h.a); } else this.#sync.set(h.a, []);
    } else if (h.cmd === "OKAY") this.#more(h.a);
    else if (h.cmd === "WRTE") {
      this.#tx("OKAY", 9, h.a); const all = this.#sync.get(h.a); all.push(...b);
      if (dec.decode(new Uint8Array(all.slice(-8, -4))) !== "QUIT") return;
      const v = new DataView(new Uint8Array(all).buffer), n = v.getUint32(4, true), path = dec.decode(new Uint8Array(all.slice(8, 8 + n))).split(",")[0], parts = [];
      for (let o = 8 + n; dec.decode(new Uint8Array(all.slice(o, o + 4))) === "DATA";) { const k = v.getUint32(o + 4, true); parts.push(...all.slice(o + 8, o + 8 + k)); o += 8 + k; }
      this.files.set(path, new Uint8Array(parts)); this.#tx("WRTE", 9, h.a, enc.encode("OKAY\0\0\0\0")); this.#tx("CLSE", 9, h.a);
    }
  }
}
