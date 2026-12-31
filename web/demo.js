// SPDX-License-Identifier: AGPL-3.0-or-later
// The simulated unit behind ?demo=1. Same interface as usb.js; never touches navigator.usb.
import { lookup, releaseName, setup } from "./lib/unit.js";

const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms / speed));
const query = new URLSearchParams(globalThis.location?.search ?? ""), speed = +query.get("speed") || 1;

const CASES = {
  fresh: "New unit, nothing installed", installed: "Installed, boot start on, mods running", nomods: "This site has no mods", unsupported: "Unknown firmware",
  goggles: "Goggles chosen by mistake", claim: "USB held by another program", grant: "Browser asks for the unit again", unplug: "Unplugged during the install",
  refused: "The unit refuses the install", crash: "A mod crashes", newfirmware: "Installed, then DJI updated to unknown firmware", o4mod: "Predecessor o4mod is enabled", charger: "USB power only", usbinstalled: "USB power only, free04 installed", paused: "Paused after failed starts", oneboot: "Firmware with one tested start",
};
const scene = query.get("case") in CASES ? query.get("case") : "fresh";

const MODS = [
  { id: "example-one", name: "Example mod one", version: "0.0.1", summary: "Exists only in the simulation.", maturity: "beta", core: true, default: true, requires: [] },
  { id: "example-two", name: "Example mod two", version: "0.0.1", summary: "Exists only in the simulation, too.", maturity: "alpha", default: false, requires: ["example-one"] },
  { id: "link", name: "Example for the Pro", version: "0.0.1", summary: "Stands for a part that was tested on one model only.", maturity: "alpha", core: true, default: true, requires: [], models: ["za5305"] },
];
const FILES = [{ path: "f4d", sha256: "0" }, ...MODS.map((m, i) => ({ path: `mods/${m.id}/bin/x`, sha256: `${i + 1}` }))];

/** What ctl.sh does, on a plain object. */
export class SimState {
  installed = false; current = ""; previous = ""; mods = []; before = []; enabled = false; bootstart = false; update = false; mods_on = false; trial = false; crash = false; mark = 0;
  fails = 0; modfails = 0; hook = "empty"; bootmode = 0; o4mod = false; o4enabled = false; refuse = null; start = Date.now(); lines = ["[8.1] boot: SIMULATED LOG"];
  uptime() { return Math.floor((Date.now() - this.start) / 1000) + 90; }
  log(text) { this.lines.push(`[${this.uptime()}.0] ctl: ${text}`); }
  #runMods() { for (const m of this.mods) m.state = !this.mods_on ? "stopped" : !m.on ? "off" : this.crash ? "restarted" : "running"; this.mark = Date.now(); }
  /** f4d clears the trial once the mods were healthy for a while. */
  look() { if (this.trial && this.mods_on && !this.crash && Date.now() - this.mark > 5000 / speed) this.trial = false; }
  commit(release, ids) {
    if (this.o4enabled) throw new Error("o4mod is still on: run 'o4mod.py uninstall' first");
    if (this.refuse) throw new Error(this.refuse);
    const old = this.mods;
    if (this.current && this.current !== release) { this.previous = this.current; this.before = old; }
    if (this.current !== release) this.trial = true;
    this.mods = ids.map((id) => ({ id, on: old.find((m) => m.id === id)?.on ?? true, state: "stopped" }));
    Object.assign(this, { installed: true, current: release, enabled: false, bootstart: false, update: false, hook: "empty", fails: 0, modfails: 0 });
    this.log(`installed ${release}`); return `installed ${release}; boot start off`;
  }
  ctl(c, [arg] = []) {
    const mod = this.mods.find((m) => m.id === arg);
    switch (c) {
      case "boot-on": case "boot-once":
        if (this.fails >= 2) throw new Error("paused after failed starts: look at the log, then reset");
        Object.assign(this, { enabled: true, bootstart: c === "boot-on", update: false, hook: "ours" }); return "queued for the next boot";
      case "boot-off": Object.assign(this, { enabled: false, bootstart: false, update: false, hook: "empty" }); return "boot start off: the next boot is stock";
      case "update-on": Object.assign(this, { enabled: true, bootstart: true, update: true, hook: "ours" }); return "ready for a DJI update; mods stay off until you install again";
      case "mods-on": this.mods_on = true; this.modfails = 0; if (this.bootmode === 0) this.#runMods(); return "mods on";
      case "mods-off": this.mods_on = false; this.#runMods(); return "mods off";
      case "mod-on": case "mod-off": if (!mod) throw new Error(`no mod '${arg}'`); mod.on = c === "mod-on"; this.#runMods(); return `${arg} ${c.slice(4)}`;
      case "rollback":
        if (!this.previous) throw new Error("no earlier release");
        [this.current, this.previous, this.mods, this.before] = [this.previous, this.current, this.before, this.mods]; this.#runMods(); return `now on ${this.current}`;
      case "reset": this.fails = this.modfails = 0; return "failure counts cleared";
      case "uninstall": Object.assign(this, { enabled: false, bootstart: false, hook: "empty" }); return "uninstalled; restart the unit for stock USB";
      case "reboot": return "restarting";
      case "log": return `${this.lines.join("\n")}\n--- mods`;
      default: throw new Error(`unknown command '${c}'`);
    }
  }
}

const state = new SimState(), usb = { serialNumber: "SIMULATION", simulated: true };
let adb = false, plugged = true, permitted = true, unplugged = () => {}, busyInstall = false;
const id = { goggles: "zv900", oneboot: "za5305" }[scene] ?? "za530", build = { unsupported: "10.00.99.99", newfirmware: "10.00.99.99", goggles: "10.00.01.00", oneboot: "10.00.17.06" }[scene] ?? "10.00.18.08";
if (["installed", "usbinstalled", "paused", "newfirmware"].includes(scene)) {
  state.commit("0.0.9-51501a7e", ["example-one"]); state.commit("0.1.0-51401a7e", ["example-one", "example-two"]);
  state.ctl("mods-on"); state.ctl("boot-on"); state.trial = false; adb = true;
}
if (scene === "crash") state.crash = true;
if (scene === "paused") { Object.assign(state, { fails: 2, hook: "empty" }); state.lines.push("[31.4] boot: ADB not healthy: back to stock USB", "[7.9] boot: 2 failed starts: paused"); }
if (scene === "o4mod") state.o4mod = state.o4enabled = true;
if (scene === "refused") state.refuse = "less than 8 MB free on /data";
if (scene === "charger") state.bootmode = 1;
if (scene === "usbinstalled") { state.bootmode = 1; adb = false; for (const m of state.mods) m.state = "stopped"; }

const wire = async (ms) => { await sleep(ms); if (!plugged) throw Object.assign(new Error("The device was disconnected."), { name: "NetworkError" }); };
function unplug() { plugged = false; unplugged(usb); setTimeout(() => { plugged = true; }, 1500); }

class SimUnit {
  usb = usb; id = id; build = build; support = lookup(backend.devices, id, build); firmware = this.support.label ?? `build ${build}`; adb = null;
  #shell = { exec: async (cmd) => { await wire(100); return { code: 0, out: cmd.includes("@@F") ? `@@F 9 ${cmd.match(/for f in (\S+)/)[1].replace("*", "simulated")}\n${btoa("SIMULATED")}\n` : cmd === "getprop" ? "[ro.serialno]: [SIMSERIAL0001]\n" : "SIMULATED SIMSERIAL0001\n" }; } };
  async openAdb({ again, onProgress }) {
    if (!adb) {
      onProgress("Turning on root ADB"); await wire(1500);
      adb = true; permitted = scene !== "grant";
      while (!await again()) await sleep(1000);
    }
    await wire(500); this.adb = this.#shell;
  }
  async status() {
    await wire(400);
    state.look(); const { o4mod, installed } = state;
    if (!installed) return { installed, o4mod, mods: [] };
    const { current, previous, enabled, bootstart, update, mods_on, fails, modfails, hook, bootmode, trial } = state;
    return structuredClone({ installed, o4mod, current, previous, enabled, bootstart, update, mods_on, fails, modfails, hook, bootmode, trial, uptime: state.uptime(), mods: state.mods });
  }
  async isInstalled() { await wire(200); return state.installed; }
  async ctl(command, args) {
    await wire(700);
    const text = state.ctl(command, args);
    if (command === "uninstall") setTimeout(() => { state.installed = false; }, 2000 / speed);
    if (command === "reboot") { adb = state.enabled && state.hook === "ours"; if (!state.bootstart) state.hook = "empty"; state.start = Date.now(); if (state.mods_on && !adb) for (const m of state.mods) m.state = "stopped"; }
    return text;
  }
  async stats() {
    if (!state.mods_on || state.bootmode) return null;
    const wave = (mid, by) => Math.round(mid + by * Math.sin(Date.now() / 5000));
    return { up: state.uptime(), cpu: wave(38, 9), f4cpu: 0, f4mem: 5200, temp: wave(61, 3), gyro: 2, gyro_chip: "ICM-40609-D", mem: [wave(180, 12), 530], data: [55, 57], f4data: 540, reclast: [41200, 56300], recage: 240 };
  }
  async log() { await wire(400); return state.ctl("log"); }
  async diag() { await wire(900); return `=== status\nSIMULATED\n\n${state.ctl("log")}`; }
  async install(bundle, { mods, onProgress }) {
    onProgress("Preparing", 0); await wire(500);
    const files = ["f4d", "f4kick", "sys/boot.sh", "sys/common.sh", "sys/ctl.sh", "sys/mods.sh", "sys/update.sh", ...mods.map((m) => `mods/${m}/bin/${m}`)];
    for (const [i, f] of files.entries()) { onProgress(`Uploading ${f}`, i / files.length); if (scene === "unplug" && i === 3 && !busyInstall) { busyInstall = true; unplug(); } await wire(450); }
    onProgress("Checking and installing. Do not switch the unit off", 1); await wire(1500);
    const release = await releaseName(bundle, mods);
    return { release, text: state.commit(release, mods) };
  }
  async close() {}
}

export const backend = {
  devices: await (await fetch(new URL("lib/devices.json", import.meta.url), { cache: "no-cache" })).json(),
  missing: null, settle: 1200 / speed, setup, timing: { wait: sleep, watchMs: 10000 / speed, healthMs: 60000 / speed },
  async pick() { await sleep(500); permitted = true; return usb; },
  present: async () => plugged && permitted ? [usb] : [],
  async connect() {
    await wire(700);
    if (scene === "claim") throw Object.assign(new Error("Failed to execute 'claimInterface' on 'USBDevice': Unable to claim interface."), { name: "NetworkError" });
    return new SimUnit();
  },
  usbInfo: async () => [{ productName: "Simulated O4", vendorId: 0x2ca3, productId: 0x20, opened: false }],
  hasAdb: () => adb, batteryMs: 45000 / speed,
  batteryOn() { state.bootmode = 0; adb = state.enabled && state.hook === "ours"; if (adb && state.mods_on) for (const m of state.mods) m.state = "running"; },
  simulateBattery() { backend.batteryOn(); unplug(); },
  onUnplug: (fn) => { unplugged = fn; },
  bundleInfo: async () => ({ schema: 1, release: "0.1.0-simulated", mods: scene === "nomods" ? [] : MODS, files: scene === "nomods" ? FILES.slice(0, 1) : FILES }),
  bundle: () => backend.bundleInfo(),
  controls(select, button) {
    select.append(...Object.entries(CASES).map(([k, v]) => new Option(v, k, false, k === scene)));
    select.onchange = () => { query.set("demo", "1"); query.set("case", select.value); location.search = query; };
    button.onclick = unplug;
  },
};
