// SPDX-License-Identifier: AGPL-3.0-or-later
import test from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { spawnSync } from "node:child_process";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { collect, zip } from "../core/report.js";
import { frame, crc8, crc16, versionQuery, parseVersion, shellFrame, MAX_SHELL_BYTES } from "../core/duml.js";
import { Unit, firmwareAdvice, setupMods, withCore, lookup, parseStats, sha256 } from "../core/unit.js";
import { FakeUnit } from "./fake.js";
import { report } from "../web/analytics.js";
import { stamped, webVersion } from "../tools/webversion.js";
const devices = JSON.parse(readFileSync(new URL("../contract/devices.json", import.meta.url)));
const text = (s) => new TextEncoder().encode(s);
const bundle = async () => ({ release: "t", files: await Promise.all([["f4d", "x"], ["sys/ctl.sh", "y"], ["mods/a/mod.conf", "z"], ["mods/b/mod.conf", "w"]].map(async ([path, s]) => ({ path, bytes: text(s), sha256: await sha256(text(s)) }))) });

test("frames carry valid checksums", () => {
  for (const f of versionQuery()) { assert.equal(f[0], 0x55); assert.equal(f[1] | (f[2] & 3) << 8, f.length); assert.equal(crc8(f.subarray(0, 3)), f[3]); assert.equal(crc16(f.subarray(0, -2)), f.at(-2) | f.at(-1) << 8); }
});
test("shell lines have a hard limit", () => { shellFrame("x".repeat(MAX_SHELL_BYTES)); assert.throws(() => shellFrame("x".repeat(MAX_SHELL_BYTES + 1))); assert.throws(() => shellFrame("a\0b")); });
test("a real version answer is read, noise and damage are not", () => {
  const f = frame([0x48, 0x2a, 0x50, 0x27, 0xc0, 0, 1, ...Buffer.from("00125a4135333035204143205665722e30001811000a1811000a010000c000", "hex")]);
  assert.deepEqual(parseVersion(new Uint8Array([1, 0x55, 9, ...f, 7])), { device: "za5305", build: "10.00.17.24" });
  f[20] ^= 1; assert.deepEqual(parseVersion(f), {}); assert.deepEqual(parseVersion(new Uint8Array(40)), {});
});
test("only listed firmware is supported", () => { assert.ok(lookup(devices, "za5305", "10.00.17.24").ok); assert.ok(!lookup(devices, "za5305", "10.00.17.99").ok); assert.ok(!lookup(devices, "zv902", "10.00.17.24").ok); });

test("usage readings", () => {
  assert.deepEqual(parseStats("up=5,gyro=2,gyro_chip=ICM-40609-D,model=5305\n"), { up: 5, gyro: 2, gyro_chip: "ICM-40609-D", model: 5305 });
  assert.deepEqual(parseStats("up=5,cpu=12,mem=100_500,temp=-3\n"), { up: 5, cpu: 12, mem: [100, 500], temp: -3 }); assert.equal(parseStats("ls: no such file\n"), null);
});
test("connect, root, install, status", async () => {
  const dev = new FakeUnit(), u = await Unit.connect(dev, { devices });
  assert.equal(u.id, "za530"); assert.equal(dev.lines.length, 0, "connecting runs nothing");
  await u.openAdb({ again: () => dev });
  assert.equal((await u.status()).installed, false);
  dev.busy = 2; // refuses twice, like a real unit right after another line
  const r = await u.install(await bundle(), { mods: ["a"] });
  assert.match(r.release, /^t-[0-9a-f]{8}$/);
  assert.deepEqual([...dev.files.keys()].map((k) => k.replace("/data/free04/stage/", "")).sort(), ["f4d", "manifest", "mods/a/mod.conf", "sys/ctl.sh"]);
  const s = await u.status(); assert.equal(s.installed, true); assert.deepEqual(s.mods, [{ id: "a", on: true, state: "running" }]);
  await assert.rejects(u.ctl("nope"), /unknown command/); await assert.rejects(u.ctl("log", ["1;reboot"]), RangeError);
  await u.close();
});
test("the recommended firmware is a tested one, and only older units are told", () => {
  for (const m of Object.values(devices.models)) assert.equal(Object.values(m.firmware).find((f) => f.label === m.recommended)?.persistent, "tested");
  assert.equal(firmwareAdvice(devices, "za5305", "10.00.17.06").state, "older"); assert.equal(firmwareAdvice(devices, "za5305", "10.00.17.24").state, "same"); assert.equal(firmwareAdvice(devices, "za530", "10.00.17.07").recommended, "01.00.0500");
  assert.equal(firmwareAdvice(devices, "za530", "10.00.19.01").state, "newer"); assert.equal(firmwareAdvice(devices, "za530", null).state, "unknown"); assert.equal(firmwareAdvice(devices, "zv900", "10.0.0.1"), null);
});
test("every model gets the core, optional parts only where they are proven, also at the next visit", () => {
  const read = (id) => { const m = JSON.parse(readFileSync(new URL(`../mods/${id}/mod.json`, import.meta.url))); return { requires: [], ...m, default: !!(m.core || m.default) }; }, b = { mods: ["link", "au_stats", "au_gyro", "recname"].map(read) };
  assert.equal(setupMods(b, "za530", null).length, 4, "the gyro on both models"); b.mods[2].models = ["za5305"];
  const first = setupMods(b, "za530", null); assert.deepEqual(first, ["link", "au_stats", "recname"], "a part proven on the Pro only"); assert.deepEqual(setupMods(b, "za530", { installed: true, mods: [{ id: "au_stats" }] }), first, "a unit from before gets the rest with the next update"); assert.deepEqual(setupMods(b, "za530", { installed: true, mods: first.map((id) => ({ id })) }), first);
  assert.equal(setupMods(b, "za5305", null).length, 4);
  assert.deepEqual(setupMods(b, "za5305", { installed: true, mods: [{ id: "link" }] }), ["link", "au_stats", "recname"], "the core always, an uninstalled gyro stays away");
  assert.deepEqual(withCore(b, "za5305", []), ["link", "au_stats", "recname"]); assert.equal(withCore(b, "za530", ["au_gyro"]).length, 4, "the gyro by choice");
});
test("the report: serial numbers out, failures listed, a ZIP others can read", async () => {
  const exec = async (cmd) => { if (cmd === "getprop") return { out: "[ro.serialno]: [ABCD12345678]\n" }; if (cmd.includes("uptime")) throw new Error("no answer"); if (cmd.includes("@@F")) return { out: cmd.includes("system.log") ? `@@F 90 /blackbox/system/system.log\n${btoa("\xff sn ABCD12345678 end 9ZZZK1200A1B2C 10001700240000\n")}\n@@F 5 /blackbox/x\n` : "" }; return { out: "x ABCD12345678\n" }; };
  const unit = { id: "za530", build: "1", firmware: "f", support: { ok: true, model: { name: "O4" } }, usb: {}, adb: { exec }, isInstalled: async () => false };
  const files = await collect({ unit, host: { "host/page.txt": "p" } }), text = (n) => new TextDecoder().decode(files.find((f) => f.name === n).bytes);
  assert.ok(!files.some((f) => new TextDecoder().decode(f.bytes).includes("ABCD12345678"))); assert.match(text("files/blackbox/system/system.log"), /sn \(serial\) end \(id\) 10001700240000/); assert.match(text("missing.txt"), /system.txt.*no answer[^]*only the last 52 of 90[^]*blackbox\/x: not readable/);
  const z = await zip(files), at = join(mkdtempSync(join(tmpdir(), "f4zip-")), "r.zip"); writeFileSync(at, z);
  const r = spawnSync("python", ["-c", "import sys,zipfile; z=zipfile.ZipFile(sys.argv[1]); print(z.testzip(), len(z.namelist()))", at], { encoding: "utf8" }); rmSync(dirname(at), { recursive: true });
  if (!r.error) assert.equal(r.stdout.trim(), `None ${files.length}`);
  assert.equal((await collect({ unit: null })).length, 3);
});
test("an answer in full blocks arrives whole", async () => {
  const dev = new FakeUnit(), u = await Unit.connect(dev, { devices }); await u.openAdb({ again: () => dev });
  assert.equal((await u.adb.exec("full blocks", 1500)).out.length, 8192); await u.close();
});
test("a damaged bundle never reaches the unit", async () => {
  const dev = new FakeUnit(), u = await Unit.connect(dev, { devices }); await u.openAdb({ again: () => dev });
  const b = await bundle(); b.files[0].bytes = text("changed"); await assert.rejects(u.install(b), /damaged/); assert.equal(dev.files.size, 0);
});
test("unsupported firmware is refused before any command", async () => {
  const dev = new FakeUnit({ answers: "10.0.19.0" }), u = await Unit.connect(dev, { devices });
  await assert.rejects(u.openAdb({ again: () => dev }), /not supported/); assert.equal(dev.lines.length, 0);
});
test("a unit that differs from its answer is refused", async () => {
  const dev = new FakeUnit({ build: "10.0.0.1" }), u = await Unit.connect(dev, { devices });
  await assert.rejects(u.openAdb({ again: () => dev }), /not what it said/);
});
test("the web page carries the version of its files (else: npm run build)", () => { const root = join(import.meta.dirname, ".."); assert.equal(stamped(root), webVersion(root)); });
test("a visitor report holds what it should, and no more", () => {
  const v = { id: "G-TEST", client: "5.9", session: "9", number: 1, page: "https://tinkairunit.org/", referrer: "", version: "1.0.0-x", language: "en-us", screen: "8x6", active: 0, engaged: false }, u = new URL(report(v, "page_view")), w = new URL(report({ ...v, number: 2, active: 70, engaged: true }, "unit_connected", { unit_model: "O4 Air Unit Pro" }));
  assert.equal(u.origin + u.pathname, "https://www.google-analytics.com/g/collect"); assert.equal(u.searchParams.get("en"), "page_view"); assert.equal(u.searchParams.get("_ss"), "1");
  assert.equal(w.searchParams.get("ep.unit_model"), "O4 Air Unit Pro"); assert.equal(w.searchParams.get("_et"), "70"); assert.equal(w.searchParams.get("_ss"), null);
});
