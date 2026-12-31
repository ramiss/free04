// SPDX-License-Identifier: AGPL-3.0-or-later
// Everything a host does with an O4, for the CLI and the web page alike. `usb` is a WebUSB USBDevice.
//   const unit = await Unit.connect(usbDevice, { devices });      reads the model and firmware only
//   await unit.openAdb({ again: () => usbDevice })                turns root ADB on until power-off
//   await unit.install(bundle, { mods, onProgress })              verified, boot start stays off
//   await unit.ctl("boot-on")                                     see COMMANDS
import { versionQuery, parseVersion, shellFrame, shellStatus } from "./duml.js";
import { Adb, findAdbInterface, withTimeout } from "./adb.js";

const ROOT = "/data/free04", STAGE = `${ROOT}/stage`;
const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms));
const hex = (b) => Array.from(b, (x) => x.toString(16).padStart(2, "0")).join("");
export const sha256 = async (bytes) => hex(new Uint8Array(await crypto.subtle.digest("SHA-256", bytes)));

export function parseStats(text) {
  const line = text.split("\n").find((l) => l.startsWith("up=")), o = {};
  if (!line) return null;
  for (const p of line.trim().split(",")) { const m = p.match(/^(\w+)=(-?\d+)(?:[_/](\d+))?$/), t = p.match(/^(\w+)=([A-Za-z][\w-]*)$/); if (t) o[t[1]] = t[2]; if (m) o[m[1]] = m[3] === undefined ? +m[2] : [+m[2], +m[3]]; }
  return o;
}

/** What `ctl` accepts, and what each does. */
export const COMMANDS = {
  "boot-on": "start root ADB (and the mods) at every power-on",
  "boot-once": "start at the next power-on only",
  "boot-off": "stock from the next power-on",
  "mods-on": "run the mods now and at every start",
  "mods-off": "stop the mods and keep them off",
  "mod-on": "turn one mod on", "mod-off": "turn one mod off",
  "update-on": "keep root across a DJI firmware update",
  rollback: "go back to the release before this one",
  reset: "clear the failure counts", uninstall: "remove free04 completely", reboot: "restart the unit",
};

/** Is this part proven on this model? Parts without a list work on all. */
export const fits = (mod, model) => !mod.models || mod.models.includes(model);
/** Proven on this model, and so is everything it needs? */
export const proven = (bundle, mod, model) => !!mod && fits(mod, model) && (mod.requires ?? []).every((r) => proven(bundle, bundle.mods.find((x) => x.id === r), model));
/** Core parts carry the other mods: every install brings them, and they can't be switched off. Only where they are proven. */
export const isCore = (bundle, mod, model) => !!mod?.core && proven(bundle, mod, model);
/** The parts a model gets when nobody chooses. */
export const defaultMods = (bundle, model) => bundle.mods.filter((m) => m.default && proven(bundle, m, model)).map((m) => m.id);
/** The chosen parts with the core and everything they need, in the bundle's order. */
export function withCore(bundle, model, chosenIds) {
  if (!bundle.mods) return chosenIds;
  const ids = new Set(), add = (id) => { const m = bundle.mods.find((x) => x.id === id); if (!m) throw new Error(`the bundle has no mod "${id}"`); if (!ids.has(id)) { ids.add(id); (m.requires ?? []).forEach(add); } };
  for (const m of bundle.mods) if (isCore(bundle, m, model)) add(m.id);
  chosenIds.forEach(add);
  return bundle.mods.map((m) => m.id).filter((id) => ids.has(id));
}
const chosen = (bundle, mods) => bundle.files.filter((f) => !f.path.startsWith("mods/") || !mods || mods.includes(f.path.split("/")[1]));
const manifestOf = (files) => files.map((f) => `${f.sha256}  ${f.path}\n`).sort().join("");
/** The name a release gets on the unit. The same files always give the same name, so it tells whether a unit is up to date. */
export const releaseName = async (bundle, mods) => `${bundle.release}-${(await sha256(new TextEncoder().encode(manifestOf(chosen(bundle, mods))))).slice(0, 8)}`;

export class UnsupportedUnit extends Error {}
/** The unit understood the request and said no; the message is the unit's own. */
export class Refused extends Error {}

function dumlPipe(device, want) {
  for (const i of device.configuration?.interfaces ?? []) for (const a of i.alternates)
    if (a.interfaceClass === 0xff && a.endpoints.some((e) => e.direction === "out" && e.endpointNumber === want.epOut) && a.endpoints.some((e) => e.direction === "in" && e.endpointNumber === want.epIn))
      return { number: i.interfaceNumber, ...want };
  throw new UnsupportedUnit("this USB device has no DJI command interface");
}

/** The model and firmware entry of contract/devices.json, or a reason why not. */
export function lookup(devices, id, build) {
  const model = devices.models[id];
  if (!model) return { ok: false, why: `this is not a supported air unit (it says "${id ?? "nothing"}")` };
  const hit = Object.entries(model.firmware).find(([, f]) => f.build === build);
  if (!hit) return { ok: false, model, why: `${model.name} firmware build ${build ?? "?"} is not supported yet` };
  return { ok: true, model, external: hit[0], ...hit[1] };
}

/** Compares the unit's firmware with the one recommended for its model: {state: "older" | "same" | "newer" | "unknown", recommended}, or null for other devices. */
export function firmwareAdvice(devices, id, build) {
  const m = devices.models[id], want = m && Object.values(m.firmware).find((f) => f.label === m.recommended);
  if (!want) return null;
  const a = String(build ?? "").split(".").map(Number), b = want.build.split(".").map(Number), i = b.findIndex((x, n) => x !== a[n]);
  return { recommended: want.label, state: a.length !== b.length || a.some(Number.isNaN) ? "unknown" : i < 0 ? "same" : a[i] < b[i] ? "older" : "newer" };
}

export class Unit {
  constructor(usb, devices) { this.usb = usb; this.devices = devices; this.adb = null; this.pipe = null; }

  /** Opens the USB device and asks who it is. Changes nothing on the unit. */
  static async connect(usb, { devices }) {
    const u = new Unit(usb, devices);
    await u.#openUsb();
    const v = await u.#ask(versionQuery(), 1500);
    u.id = v.device; u.build = v.build; u.support = lookup(devices, u.id, u.build);
    u.firmware = u.support.label ?? (u.build && `build ${u.build}`);
    return u;
  }
  async #openUsb() {
    if (!this.usb.opened) await this.usb.open();
    if (!this.usb.configuration) await this.usb.selectConfiguration(1);
    this.pipe = dumlPipe(this.usb, this.devices.usb.duml);
    await this.usb.claimInterface(this.pipe.number);
    this.#listen(this.usb);
  }
  #heard = new Uint8Array(0);
  /** Reads the command pipe for as long as the device is open. The unit talks once a second even when
   *  not asked; if nobody listens, its service blocks and ignores our next line. */
  async #listen(usb) {
    for (let errors = 0; usb === this.usb && usb.opened && errors < 20;) {
      try {
        const r = await usb.transferIn(this.pipe.epIn, 4096), add = new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength), old = this.#heard.slice(-8192);
        this.#heard = new Uint8Array(old.length + add.length); this.#heard.set(old); this.#heard.set(add, old.length); errors = 0;
      } catch { errors++; await sleep(50); }
    }
  }
  /** Writes frames; returns the version answer as soon as it is there, or {} after `ms`. */
  async #ask(list, ms) {
    this.#heard = new Uint8Array(0);
    for (const f of list) await withTimeout(this.usb.transferOut(this.pipe.epOut, f), 2000, "USB");
    for (const end = Date.now() + ms; Date.now() < end;) { await sleep(20); const v = parseVersion(this.#heard); if (v.device) return v; }
    return {};
  }
  #seq = 0x9000;
  /** Runs a shell line in dji_services. No output and no result: use ctl() where one is needed. The unit
   *  takes one line at a time and answers 0 when it took it; right after another line it refuses. */
  async #blind(cmd) {
    for (let i = 0; i < 25; i++, await sleep(300)) {
      const seq = this.#seq++ & 0xffff; this.#heard = new Uint8Array(0);
      await withTimeout(this.usb.transferOut(this.pipe.epOut, shellFrame(cmd, seq)), 2000, "USB");
      let status;
      for (const end = Date.now() + 2000; status === undefined && Date.now() < end; await sleep(20)) status = shellStatus(this.#heard, seq);
      if (status === 0) return;
      if (status === undefined) throw new Error("the unit did not confirm the command; restart it and try again");
    }
    throw new Error("the unit stays busy; restart it and try again");
  }
  #mustBeSupported() { if (!this.support?.ok) throw new UnsupportedUnit(this.support?.why ?? "unknown unit"); }

  /** Root ADB, until power-off unless boot start is on. USB drops out for a few seconds; `again`
   *  returns the USBDevice when it is back (null while it is not). */
  async openAdb({ again, onProgress = () => {} } = {}) {
    // Unknown firmware: nothing is switched on, but where root ADB runs already (after an update in
    // update mode) status, log, boot-off and uninstall must stay reachable. install() still refuses.
    if (!findAdbInterface(this.usb) || !this.support?.model) this.#mustBeSupported();
    if (!findAdbInterface(this.usb)) {
      onProgress("Turning on root ADB");
      await this.#blind("(setprop service.adb.root 1;setprop sys.usb.config none;sleep 2;setprop sys.usb.config rndis,mass_storage,bulk,acm,adb) </dev/null >/dev/null 2>&1 &");
      await this.usb.close().catch(() => {});
      let back = null, last;
      for (let i = 0; i < 40 && !back; i++) {
        await sleep(1000);
        const d = await again?.();
        if (!d) continue;
        try { this.usb = d; await this.#openUsb(); if (findAdbInterface(d)) back = d; else await d.close().catch(() => {}); } catch (e) { last = e; /* still coming up */ }
      }
      if (!back) throw new Error("The unit did not come back with ADB. Power-cycle it (battery and USB) and try again." + (last ? ` Last error: ${last.message}` : ""), { cause: last });
    }
    this.adb = await Adb.open(this.usb);
    const props = (await this.adb.exec("id -u; getprop ro.product.device; getprop dji.prop.external_version; getprop ro.dji.build.version")).out.trim().split("\n");
    const s = this.support;
    if (props[0] !== "0" || props[1] !== s.model.product || (s.ok && props[2] !== s.external) || props[3] !== this.build)
      throw new UnsupportedUnit(`the unit is not what it said: uid ${props[0]}, ${props.slice(1).join(" ")}`);
    return this.adb;
  }

  /** Runs one change through ctl.sh in dji_services and returns its answer; throws with the unit's own words. */
  async ctl(command, args = [], { ms = 60000, dir = ROOT } = {}) {
    if (!this.adb) throw new Error("open ADB first");
    for (const w of [command, ...args]) if (!/^[A-Za-z0-9._-]+$/.test(w)) throw new RangeError(`bad argument "${w}"`);
    if ((await this.adb.exec(`[ -f ${dir}/ctl.sh ]`)).code) throw new Error(dir === ROOT ? "free04 is not installed on this unit" : "the upload is not complete on the unit; nothing was changed");
    const nonce = hex(crypto.getRandomValues(new Uint8Array(6))), out = `${ROOT}/run/ctl.${nonce}`;
    await this.#blind(`sh ${dir}/ctl.sh ${nonce} ${[command, ...args].join(" ")} </dev/null >/dev/null 2>&1 &`);
    for (const end = Date.now() + ms; Date.now() < end; await sleep(300)) {
      const r = await this.adb.exec(`[ -f ${out} ] && cat ${out}; true`), m = r.out.match(/^rc=(\d+)\s*$/m);
      if (!m) continue;
      await this.adb.exec(`rm -f ${out}; true`);
      const text = r.out.slice(0, m.index).trim();
      if (m[1] !== "0") throw new Refused(text || `${command} failed`);
      return text;
    }
    throw new Error(`${command}: the unit gave no answer, so it is not known whether this was done. Read its status before you go on.`);
  }

  async isInstalled() { return (await this.adb.exec(`[ -f ${ROOT}/ctl.sh ]`)).code === 0; }

  /** {installed, build, current, bootstart, hook, fails, ..., mods: [{id, on, state}]} */
  async status() {
    if (!(await this.isInstalled())) return { installed: false, o4mod: (await this.adb.exec("[ -d /data/o4mod ]")).code === 0, mods: [] };
    const s = { installed: true, mods: [] };
    for (const l of (await this.ctl("status")).split("\n")) {
      const i = l.indexOf("="), k = l.slice(0, i), v = l.slice(i + 1);
      if (k === "mod") { const [id, on, ...st] = v.split(" "); s.mods.push({ id, on: on === "on", state: st.join(" ") }); }
      else if (i > 0) s[k] = ["known", "adb", "enabled", "bootstart", "update", "mods_on", "trial", "o4mod"].includes(k) ? v === "1" : ["fails", "modfails", "cuts", "uptime", "bootmode"].includes(k) ? (v === "" ? NaN : +v) : v;
    }
    return s;
  }
  /** The last reading of the `au_stats` mod (new every 2 s), or null while it does not run. Costs the unit
   *  nothing but a folder listing (not `ls`: it wants file details, which SELinux denies). {up, cpu, f4cpu, f4mem, temp, mem: [free, total], data: [..], rec: [..]} in %, KB, C, MB */
  async stats() { return parseStats((await this.adb.exec('for f in /dev/socket/free04/au_stats/now/*; do echo "${f##*/}"; done')).out); }
  /** One text with state, storage, processes and all logs of the unit, for a problem report. No serial numbers. */
  async diag() { return this.ctl("diag"); }
  async log(lines = 80) { return this.ctl("log", [String(lines)]); }

  /** Installs a bundle ({release, files: [{path, sha256, bytes}]}); `mods` limits which mods go along.
   *  Every file is checked here and again on the unit before anything is switched over. */
  async install(bundle, { mods = null, onProgress = () => {} } = {}) {
    this.#mustBeSupported();
    if (mods) mods = withCore(bundle, this.id, mods);
    const files = chosen(bundle, mods);
    if (!files.some((f) => f.path === "sys/ctl.sh") || !files.some((f) => f.path === "f4d")) throw new Error("the bundle is incomplete");
    for (const f of files) {
      if (!/^[A-Za-z0-9._/-]+$/.test(f.path) || f.path.includes("..") || f.path.startsWith("/")) throw new Error(`bad path in the bundle: ${f.path}`);
      if (await sha256(f.bytes) !== f.sha256) throw new Error(`${f.path} in the bundle is damaged`);
    }
    const manifest = manifestOf(files), release = await releaseName(bundle, mods);
    const dirs = [...new Set(files.map((f) => f.path.split("/").slice(0, -1).join("/")).filter(Boolean))];
    onProgress("Preparing", 0);
    const mark = hex(crypto.getRandomValues(new Uint8Array(4)));
    await this.#blind(`rm -rf ${STAGE};mkdir -p ${STAGE} ${ROOT}/run;chmod 700 ${ROOT} ${STAGE};echo ${mark}>${ROOT}/run/stage`);
    let ready = false;
    for (let i = 0; i < 20 && !ready; i++) { await sleep(250); ready = (await this.adb.exec(`cat ${ROOT}/run/stage 2>/dev/null; true`)).out.trim() === mark; }
    if (!ready) throw new Error("the unit did not prepare the upload folder; nothing was installed");
    const mk = await this.adb.exec(`cd ${STAGE} && mkdir -p ${dirs.join(" ")}`);
    if (mk.code) throw new Error("could not create the upload folder: " + mk.out);
    let done = 0; const total = files.reduce((n, f) => n + f.bytes.length, 0);
    for (const f of files) { onProgress(`Uploading ${f.path}`, done / total); await this.adb.push(`${STAGE}/${f.path}`, f.bytes, 0o600); done += f.bytes.length; }
    await this.adb.push(`${STAGE}/manifest`, new TextEncoder().encode(manifest), 0o600);
    onProgress("Checking and installing. Do not switch the unit off", 1);
    const text = await this.ctl("commit", [release], { dir: `${STAGE}/sys`, ms: 90000 });
    return { release, text };
  }

  async close() { await this.adb?.close(); this.adb = null; await this.usb.close().catch(() => {}); }
}

/** The mods a one-click setup gives this unit: the core, and the user's own choice, or on a new unit the default ones. */
export const setupMods = (bundle, model, status) => withCore(bundle, model, status?.installed ? status.mods.map((m) => m.id).filter((id) => bundle.mods.some((m) => m.id === id)) : defaultMods(bundle, model));
/** Everything in one go on a unit with root ADB: install or update, start the mods, and only when they ran well for 10 seconds turn boot
 *  start on. `mods`: the choice, if not setupMods(). `boot`: "on", "once" or "off" (leaves it off after an install). `getBundle` is asked only when files are needed. Returns {release, installed, boot, usbOnly}. boot: "on", or "once" (firmware on which only
 *  one start was tested). usbOnly: no battery, so DJI runs no camera or radio and the mods cannot be watched; they first run at the next
 *  start from the battery, after root ADB and with the launcher's own protection. Any error leaves boot start as ctl.sh left it: off after an install. */
export async function setup(unit, info, getBundle, { mods: choice = null, boot: wanted = null, onProgress = () => {}, wait = (ms) => sleep(ms), watchMs = 10000, healthMs = 60000 } = {}) {
  let s = await unit.status();
  if (s.fails >= 2 || s.modfails >= 2) throw new Refused("free04 is paused after failed starts. Read the log, clear the failure counts, then try again.");
  const mods = choice ? withCore(info, unit.id, choice) : setupMods(info, unit.id, s), release = await releaseName(info, mods), installed = !s.installed || s.current !== release || s.update;
  if (installed) {
    await unit.install(await getBundle(), { mods, onProgress });
    onProgress("Reading the state"); s = await unit.status();
    if (s.current !== release) throw new Error(`the unit reports release ${s.current}, not ${release}; boot start stays off`);
  }
  const asleep = s.mods.filter((m) => !m.on && isCore(info, info.mods.find((x) => x.id === m.id), unit.id));
  for (const m of asleep) { onProgress(`Switching ${m.id} on`); await unit.ctl("mod-on", [m.id]); }
  if (asleep.length) s = await unit.status();
  if (![0, 1].includes(s.bootmode)) throw new Error("the unit does not say how it was started, so boot start stays as it is. Restart it and try again.");
  const usbOnly = s.bootmode === 1;
  const down = () => s.mods.filter((m) => m.on && !["running", "finished"].includes(m.state));
  const start = mods.length > 0 && (installed || !s.mods_on || down().length > 0);
  if (usbOnly ? mods.length > 0 && !s.mods_on : start) { onProgress(usbOnly ? "Switching the mods on" : "Starting the mods"); await unit.ctl("mods-on"); }
  // Every start that failed so far showed it at once: the third crash came after 3.5 s, and the launcher stops all for low memory after
  // about 6 s. After these 10 s it goes on watching by itself, and goes back a release if this one fails twice.
  for (let up = 0, end = Date.now() + healthMs; start && !usbOnly && (!up || Date.now() - up < watchMs);) {
    onProgress(`Watching the mods for ${Math.round(watchMs / 1000)} seconds`); await wait(1000); s = await unit.status();
    const fell = s.mods.filter((m) => m.on && ["crashed", "restarted", "restarting"].includes(m.state)), d = down();
    if (fell.length || (up && d.length) || Date.now() > end) throw new Error(`the mods did not run well (${(fell.length ? fell : d).map((m) => `${m.id}: ${m.state}`).join(", ") || "no result in time"}). ${s.bootstart ? "Boot start was left as it is" : "Boot start stays off"}; read the log.`);
    if (!up && !d.length) up = Date.now();
  }
  const boot = wanted ?? (unit.support.persistent === "tested" ? "on" : "once");
  if (boot !== "off" && (s.hook !== "ours" || !s.enabled || s.bootstart !== (boot === "on"))) { onProgress("Turning boot start on"); await unit.ctl(`boot-${boot}`); }
  return { release, installed, boot, usbOnly };
}

/** Reads a bundle folder: `get(path)` returns its bytes. */
export async function loadBundle(get) {
  const j = JSON.parse(new TextDecoder().decode(await get("bundle.json")));
  if (j.schema !== 1) throw new Error("this bundle needs a newer free04");
  j.files = await Promise.all(j.files.map(async (f) => ({ ...f, bytes: await get(f.path) })));
  return j;
}
