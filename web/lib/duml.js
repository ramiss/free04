// SPDX-License-Identifier: AGPL-3.0-or-later
// DUML framing and DJI's blackbox shell command. No I/O, no dependencies; runs in browsers and Node.
// Ported from openO4 (MIT, (c) 2026 oxyp1e) and tinkerglass (AGPL-3.0-or-later). See NOTICE.
const table = (poly) => Uint16Array.from({ length: 256 }, (_, v) => {
  for (let k = 0; k < 8; k++) v = v & 1 ? (v >>> 1) ^ poly : v >>> 1;
  return v;
});
const T8 = table(0x8c), T16 = table(0x8408);
export const crc8 = (d) => d.reduce((c, b) => T8[(c ^ b) & 0xff], 0x77);
export const crc16 = (d) => d.reduce((c, b) => T16[(c ^ b) & 0xff] ^ (c >>> 8), 0x3692);

/** 0x55, length, version, crc8, body, crc16 (little endian). */
export function frame(body) {
  const n = body.length + 6;
  if (n > 0x3ff) throw new RangeError("DUML frame too long");
  const out = new Uint8Array(n);
  out.set([0x55, n & 0xff, (n >> 8) | 4]);
  out[3] = crc8(out.subarray(0, 3));
  out.set(body, 4);
  const c = crc16(out.subarray(0, n - 2));
  out.set([c & 0xff, c >> 8], n - 2);
  return out;
}

/** DJI's version query (00/01) to the upgrade service, a few times. It only reads. */
export const versionQuery = () => [0, 1, 2].map((i) => frame([0x2a, 0x48, 0x50 + i, 0x27, 0x40, 0x00, 0x01]));

export const MAX_SHELL_BYTES = 249; // 255 minus "foo;" and the parentheses

/** One shell line for the unit's dji_services domain. There is no output: write it to a file.
 *  DJI's handler puts the text into two or three commands, some with a suffix. In parentheses all but
 *  the first are syntax errors, so the line runs once (measured on a Pro, 01.00.0800). */
export function shellFrame(cmd, seq = 0x9000) {
  if (cmd.includes("\0")) throw new RangeError("command must not contain NUL");
  const text = new TextEncoder().encode(`foo;(${cmd})`);
  if (text.length > MAX_SHELL_BYTES + 6) throw new RangeError(`command too long (${text.length - 6} > ${MAX_SHELL_BYTES} bytes)`);
  return frame([0x0a, 0x1d, seq & 0xff, seq >> 8, 0x40, 0x19, 0x31, 1, 2, 0, text.length, ...text, 0]);
}

/** All whole frames in a raw byte stream; anything else is skipped. */
export function frames(blob) {
  const out = [];
  for (let i = 0; i + 13 <= blob.length;) {
    const len = blob[i + 1] | ((blob[i + 2] & 3) << 8), f = blob.subarray(i, i + len);
    if (f[0] !== 0x55 || len < 13 || f.length < len || crc8(f.subarray(0, 3)) !== f[3] || crc16(f.subarray(0, len - 2)) !== (f[len - 2] | f[len - 1] << 8)) { i++; continue; }
    out.push(f); i += len;
  }
  return out;
}

/** {device: "za5305", build: "10.00.17.24"} from the answer to versionQuery(), or {}. */
export function parseVersion(blob) {
  for (const f of frames(blob)) {
    const p = f.subarray(11, f.length - 2);     // status, 0x12, 16 bytes "ZA5305 AC Ver.0", build (little endian), ...
    if (f[4] !== 0x48 || !(f[8] & 0x80) || f[9] !== 0 || f[10] !== 1 || p.length < 22 || p[0] !== 0) continue;
    const name = String.fromCharCode(...p.subarray(2, 18)).match(/^[A-Za-z0-9]+/)?.[0]?.toLowerCase();
    if (name) return { device: name, build: [p[21], p[20], p[19], p[18]].map((n) => String(n).padStart(2, "0")).join(".") };
  }
  return {};
}

/** The unit's answer to the shellFrame() with this seq: 0 = taken, other = refused, undefined = none yet. */
export const shellStatus = (blob, seq) => frames(blob).find((f) => (f[8] & 0x80) && f[9] === 0x19 && f[10] === 0x31 && (f[6] | f[7] << 8) === seq)?.[11];
