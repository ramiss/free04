// SPDX-License-Identifier: AGPL-3.0-or-later
// One ZIP with everything a problem report needs. Only reads. Whatever cannot be read is listed in
// missing.txt instead of ending the report, and without a unit or root the rest still comes.
const enc = new TextEncoder(), MB = 1 << 20;

/** A script that prints files as "@@F <size> <path>" plus base64: the last `max` bytes of each, or the first (`cut` = head). */
const dump = (find, max, cut = "tail") => `n=0; for f in ${find}; do [ -f "$f" ] || continue; n=$((n+1)); [ $n -gt 40 ] && break; echo "@@F $(wc -c < "$f" 2>/dev/null) $f"; ${cut} -c ${max} "$f" 2>/dev/null | base64; done`;

const TEXTS = {
  "unit/properties.txt": "getprop",
  "unit/system.txt": "date; uptime; uname -a; echo; cat /proc/meminfo; echo; cat /proc/loadavg; echo; df -k; echo; cat /proc/mounts; echo; getenforce; cat /proc/modules",
  "unit/processes.txt": "ps -A -o PID,PPID,USER,RSS,ETIME,LABEL,ARGS 2>/dev/null || ps -A",
  "unit/usb.txt": "getprop sys.usb.config; getprop sys.usb.state; cat /sys/class/android_usb/android0/state",
  "free04/files.txt": "find /data/free04 /dev/socket/free04 2>/dev/null",
};
const OURS = [["/data/free04/log/*.log /data/free04/log/*.log.1", MB], ["/data/free04/state/* /data/free04/state/off/* /data/free04/current /data/free04/previous /data/free04/known /data/free04/v/*/manifest", 65536]];
const DJI = [["/blackbox/system/system.log /blackbox/camera/log/cam.log", 2 * MB], ["/blackbox/system/kmsg.log /blackbox/system/kmsg.log.1 /blackbox/system/upgrade.log", MB], ["$(ls -t /blackbox/system/hms/*.log 2>/dev/null | head -2)", 256 << 10],
  ["$(ls -dt /blackbox/system/crash_log/*/* /blackbox/system/tombstones/* 2>/dev/null | head -12)", 65536, "head"], ["/blackbox/info/* /blackbox/flight_latest", 65536], ["$(for f in /blackbox/flight[0-9]*/*/*.log; do [ -f $f ] && l=${f%/*/*}; done; echo $l/*/*.log)", MB]];

const SECRET = /serial|\.sn\b|_sn\b|imei|macaddr|\bmac\b/i;
/** The form of DJI's serial numbers, also of parts and paired devices: 14 to 20 capitals and digits, not a plain hex number. */
const DJI_NUMBER = /\b(?=[0-9A-Z]*\d)(?=[0-9A-Z]*[G-Z])[0-9A-Z]{14,20}\b/g;
/** Serial numbers this unit is known to have, from its properties and USB. */
function secrets(props, usb) {
  const s = new Set([usb?.serialNumber, usb?.productName?.split("-").at(-1)]);
  for (const m of props.matchAll(/^\[([^\]]+)\]: \[([^\]]*)\]/gm)) if (SECRET.test(m[1])) s.add(m[2]);
  return [...s].filter((x) => x && x.length >= 8 && /\d/.test(x));
}

export function describeUsb(d) {
  const lines = [`${d.productName?.split("-")[0] ?? "?"}  ${(d.vendorId ?? 0).toString(16)}:${(d.productId ?? 0).toString(16)}  open: ${!!d.opened}`];
  for (const i of d.configuration?.interfaces ?? []) for (const a of i.alternates) lines.push(`  interface ${i.interfaceNumber}  class ${a.interfaceClass}/${a.interfaceSubclass}/${a.interfaceProtocol}  ${a.interfaceName ?? ""}  claimed: ${!!i.claimed}  ${a.endpoints.map((e) => `${e.direction} ${e.endpointNumber} ${e.type}`).join(", ")}`);
  if (!d.configuration) lines.push("  no configuration chosen");
  return lines.join("\n");
}

/** Returns [{name, bytes}]. `host`: {name: text} from the caller. `dji`: also the last part of DJI's own logs. */
export async function collect({ unit = null, status = null, host = {}, usb = [], dji = true, onProgress = () => {} } = {}) {
  const files = [], missing = [], texts = new Map(Object.entries(host));
  texts.set("host/usb.txt", usb.map(describeUsb).join("\n\n") || "no device that this program may see");
  if (unit) texts.set("unit/identity.txt", `${unit.support.model?.name ?? "unknown model"}\nid ${unit.id}\nbuild ${unit.build}\nfirmware ${unit.firmware}\nsupported ${unit.support.ok}${unit.support.why ? `: ${unit.support.why}` : ""}\nroot ADB open ${!!unit.adb}\n`);
  let raw = [];
  if (unit?.adb) {
    const jobs = Object.keys(TEXTS).length + OURS.length + (dji ? DJI.length : 0) + 1; let done = 0;
    const step = async (what, job) => { onProgress(`Reading ${what}`, done++ / jobs); try { await job(); } catch (e) { missing.push(`${what}: ${e.message}`); } };
    for (const [name, cmd] of Object.entries(TEXTS)) await step(name, async () => { const r = await unit.adb.exec(cmd, 20000); texts.set(name, r.out); });
    await step("free04/diagnostics.txt", async () => { if (await unit.isInstalled()) texts.set("free04/diagnostics.txt", await unit.diag()); else missing.push("free04: not installed on this unit"); });
    for (const [find, max, cut] of [...OURS, ...(dji ? DJI : [])]) await step(find.match(/\/[\w/]+/)[0], async () => {
      const { out } = await unit.adb.exec(dump(find, max, cut), 30000);
      for (const part of out.split(/^@@F /m).slice(1)) {
        const nl = part.indexOf("\n"), [, size, path] = part.slice(0, nl).match(/^(\d*) (.*)$/), b = Uint8Array.from(atob(part.slice(nl).replace(/\s/g, "")), (c) => c.charCodeAt(0));
        if (!b.length && size !== "0") { missing.push(`${path}: not readable`); continue; }
        if (+size > b.length) missing.push(`${path}: only the ${cut === "head" ? "first" : "last"} ${b.length} of ${size} bytes`);
        raw.push([path.replace(/^\//, ""), b]);
      }
    });
  } else missing.push(unit ? "The unit's logs: root ADB is not open" : "The unit's logs: no unit is connected");
  if (!dji) missing.push("DJI's own logs: left out by choice");
  const hide = secrets(texts.get("unit/properties.txt") ?? "", unit?.usb), clean = (t) => hide.reduce((s, x) => s.replaceAll(x, "(serial)"), t).replace(DJI_NUMBER, "(id)");
  const text = (name, t) => files.push({ name, bytes: enc.encode(clean(t)) });
  text("summary.json", JSON.stringify({ report: 1, created: new Date().toISOString(), unit: unit && { id: unit.id, build: unit.build, firmware: unit.firmware, supported: unit.support.ok, root: !!unit.adb }, status, djiLogs: !!dji }, null, 2));
  for (const [name, t] of texts) text(name, t);
  // DJI's logs hold stray binary bytes: one character per byte, so that everything else stays as it is
  for (const [path, b] of raw) {
    let t = ""; for (let i = 0; i < b.length; i += 32768) t += String.fromCharCode(...b.subarray(i, i + 32768));
    files.push({ name: `files/${path}`, bytes: Uint8Array.from(clean(t), (c) => c.charCodeAt(0)) });
  }
  text("missing.txt", missing.join("\n") || "nothing");
  return files;
}

const TABLE = Uint32Array.from({ length: 256 }, (_, n) => { for (let k = 0; k < 8; k++) n = n & 1 ? 0xedb88320 ^ (n >>> 1) : n >>> 1; return n >>> 0; });
const crc32 = (b) => { let c = 0xffffffff; for (const x of b) c = TABLE[(c ^ x) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0; };
const deflate = async (b) => new Uint8Array(await new Response(new Blob([b]).stream().pipeThrough(new CompressionStream("deflate-raw"))).arrayBuffer());
/** A plain ZIP file of [{name, bytes}]. */
export async function zip(files, now = new Date()) {
  const out = [], dir = []; let at = 0;
  const time = (now.getHours() << 11) | (now.getMinutes() << 5) | (now.getSeconds() >> 1), date = ((now.getFullYear() - 1980) << 9) | ((now.getMonth() + 1) << 5) | now.getDate();
  const head = (sig, fields) => { const b = new Uint8Array(4 + fields.reduce((n, [s]) => n + s, 0)), v = new DataView(b.buffer); v.setUint32(0, sig, true); let o = 4; for (const [s, x] of fields) { s === 4 ? v.setUint32(o, x, true) : v.setUint16(o, x, true); o += s; } return b; };
  for (const f of files) {
    const name = enc.encode(f.name), small = await deflate(f.bytes).catch(() => f.bytes), packed = small.length < f.bytes.length, data = packed ? small : f.bytes;
    const common = [[2, 20], [2, 0x800], [2, packed ? 8 : 0], [2, time], [2, date], [4, crc32(f.bytes)], [4, data.length], [4, f.bytes.length], [2, name.length], [2, 0]];
    const h = head(0x04034b50, common); out.push(h, name, data);
    dir.push(head(0x02014b50, [[2, 20], ...common, [2, 0], [2, 0], [2, 0], [4, 0], [4, at]]), name); at += h.length + name.length + data.length;
  }
  const size = dir.reduce((n, b) => n + b.length, 0), all = [...out, ...dir, head(0x06054b50, [[2, 0], [2, 0], [2, files.length], [2, files.length], [4, size], [4, at], [2, 0]])];
  const z = new Uint8Array(all.reduce((n, b) => n + b.length, 0)); let o = 0; for (const b of all) { z.set(b, o); o += b.length; } return z;
}
