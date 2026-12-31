// SPDX-License-Identifier: AGPL-3.0-or-later
// The page. One state object S, one render(), and every action goes through run(), which locks the
// buttons. Text from the unit or the bundle only ever reaches the page as text, never as HTML.
import { explain, system } from "./advice.js";
import { firmwareAdvice, isCore, proven, releaseName, setupMods } from "./lib/unit.js";
import { collect, zip } from "./lib/report.js";
import { MEASUREMENT_ID, startAnalytics, track } from "./analytics.js";

const WEB = "1.0.0-f5dfdc15";      // written by tools/build.js

const $ = (id) => document.getElementById(id);
const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };
const show = (id, on) => { $(id).hidden = !on; };
const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms));
const demo = new URLSearchParams(location.search).has("demo");

let B;                          // usb.js, or demo.js with ?demo=1
const S = {
  unit: null, root: false, status: null,       // status: what the unit answered last, null = not read
  bundle: null, bundleError: null, ack: false, latest: null, latestFor: null,      // latest: the release a one-click setup would give this unit picked: new Set(), pickedFor: null,
  busy: null, grant: null, log: null, noRoot: false, gyro: null,       // gyro: the chip as AU Stats names it; noRoot: a start from the battery did not turn root on
          // busy: {what, text, part, writes}
};

// --- what the state means ---
const step = () => !S.unit ? "connect" : !S.root ? (S.unit.support.ok ? "root" : "unsupported") : !S.status ? "unread" : S.status.installed ? "ready" : "install";
const onUnit = () => S.status?.mods ?? [];
const maxFails = () => B.devices.limits.maxFailedStarts;
const paused = (s) => !!s?.installed && (s.fails >= maxFails() || s.modfails >= maxFails());
/** Nothing left for the one-click setup: newest release, running, and starting at every power-on. */
const allDone = () => { const s = S.status, b = s?.installed && boot(s); return !!b && s.current === S.latest && s.mods_on && s.mods.every((m) => m.on || !isCore(S.bundle, S.bundle?.mods.find((x) => x.id === m.id), S.unit.id)) && (usbOnly() || s.mods.every((m) => !m.on || ["running", "finished"].includes(m.state))) && b.key === (S.unit.support.persistent === "tested" ? "boot-on" : "boot-once"); };
const normalStart = () => S.status?.bootmode === 0, usbOnly = () => S.status?.bootmode === 1, startKnown = () => normalStart() || usbOnly();

function boot(s) {
  if (s.fails >= maxFails()) return { key: null, short: "paused", text: `Paused after ${s.fails} failed starts. The next boot is stock.` };
  if (s.update) return { key: null, short: "update mode", text: s.hook === "ours" ? "Update mode. Root is queued for the next boot, the mods stay off." : "Update mode, but nothing is queued for the next boot." };
  if (s.hook === "foreign") return { key: null, short: "blocked by DJI", text: "DJI has a command of its own queued. Do one full power-off (battery and USB), start the unit and connect again." };
  if (!s.enabled) return { key: "boot-off", short: "off", text: "Off. The next boot is stock." };
  if (s.bootstart) return s.hook === "ours" ? { key: "boot-on", short: "on", text: "On, and queued for the next boot." }
    : { key: null, short: "on, not queued", text: "On, but not queued: right now the next boot would be stock. The unit queues it about a minute after a healthy start; then connect again. If it stays like this, look at the log and press On." };
  return s.hook === "ours" ? { key: "boot-once", short: "next power-on only", text: "Next power-on only. It is queued for the next boot." }
    : { key: "boot-off", short: "off", text: "Off. The one start you allowed is used up; the next boot is stock." };
}
const MOD_STATE = { running: "running", starting: "starting", restarting: "restarting after a crash", restarted: "running again after a crash", stopped: "not running", off: "not running", finished: "finished its work", crashed: "switched off after repeated crashes" };

function nextStep(s) {
  const b = boot(s);
  if (!S.unit.support.ok) return "free04 does not start by itself on this firmware, because it was not installed for it. Uninstall it, or leave it until this firmware is supported.";
  if (s.fails >= maxFails()) return "Read the log to see why the starts failed. Then clear the failure counts and choose boot start again.";
  if (s.update) return "Disconnect here and do the firmware update with DJI Assistant 2. Afterwards install again. Without an update, choose boot start below to leave update mode.";
  if (s.hook === "foreign") return b.text;
  if (!startKnown()) return "The unit does not say how it was started. Restart it and connect again.";
  if (b.key === "boot-off") return "Choose whether free04 starts by itself. For a first try take “Next power-on only”.";
  if (s.modfails >= maxFails()) return "The mods are paused after failed starts. Read the log, then clear the failure counts and press “Start the mods”.";
  if (s.mods.length && !s.mods_on) return "The mods are installed but off. Press “Start the mods”.";
  if (usbOnly() && s.mods_on && b.key) return (S.latest && S.unit.support.ok && s.current !== S.latest ? "An update is available, see above. " : "Everything is installed; nothing is pending on this page. ") + "On USB power only, camera, radio and mods stay off. Unplug USB and start the unit from its battery, antennas on: root and the mods start then.";
  if (s.mods_on && s.mods.some((m) => m.on) && s.mods.every((m) => ["stopped", "off"].includes(m.state))) return "The mods are on but not running right now. “Start the mods” does that.";
  if (b.key) return "Nothing left to do. To use it, do a full power-off (battery and USB), then start the unit from its battery, antennas on.";
  return b.text;
}

// --- running things ---
const trace = [];               // everything that happened on this page, for the diagnostics
const remember = (text) => { trace.push(`${new Date().toISOString()}  ${text}`); if (trace.length > 2000) trace.shift(); };
function note(text, bad = false) {
  const now = new Date(); remember(`${bad ? "PROBLEM: " : ""}${text}`);
  $("history").prepend(el("li", { className: bad ? "bad" : "" }, el("time", { dateTime: now.toISOString(), textContent: now.toLocaleTimeString() }), text));
  show("history-none", false);
}
function notice(text) { $("notice").textContent = text ?? ""; show("notice", !!text); if (text) note(text); }
function problem(p) {
  show("problem", !!p);
  if (!p) return;
  $("problem-title").textContent = p.title; $("problem-text").textContent = p.text;
  $("problem-tips").replaceChildren(...p.tips.map((t) => el("li", { textContent: t })));
  note(`${p.title}. ${p.text}`, true);
  $("problem").focus({ preventScroll: true }); $("problem").scrollIntoView({ block: "center" });
}
function progress(text, part = null) { if (S.busy) { if (S.busy.text !== text) remember(`  ${text}`); Object.assign(S.busy, { text, part }); renderBusy(); } }

async function dropUnit() {
  const u = S.unit;
  Object.assign(S, { unit: null, root: false, status: null, log: null, pickedFor: null, noRoot: false, gyro: null });
  await Promise.race([u?.close().catch(() => {}), sleep(1000)]);
}
const isGone = async () => !!S.unit && !(await B.present()).includes(S.unit.usb);
const refresh = async () => { S.status = await S.unit.status(); };

/** One action at a time. After an error the real state is read again, because half of it may have happened. */
async function run(what, job, { writes = false } = {}) {
  if (S.busy) return;
  const focus = document.activeElement;
  S.busy = { what, text: what, part: null, writes }; remember(`> ${what}`);
  problem(null); notice(null); render();
  let failed = null;
  try { await job(); }
  catch (e) {
    console.error(e); remember(`ERROR at "${S.busy.text}": ${e?.stack ?? e}${e?.cause ? `\n  cause: ${e.cause?.stack ?? e.cause}` : ""}`);
    failed = explain(S.busy.text.replace(/…$/, ""), e, { seen: S.busy.seen });
    await sleep(300);                                   // let a "disconnected" arrive
    if (await isGone()) {
      failed = { title: "The unit was unplugged or lost power", text: `Interrupted at: ${S.busy.text}`, tips: [
        writes ? "Connect again and read the state before you do anything else. An upload that was cut off switches nothing over." : "Connect again to go on.",
        "If the battery stayed on, root may still be on."] };
      await dropUnit();
    } else if (S.root) { progress("Reading the state again"); await refresh().catch(() => { S.status = null; }); }
  }
  S.busy = null; render();
  if (failed) { problem(failed); track("action_failed", { action: what }); }
  else if (document.activeElement === document.body && !focus?.disabled) focus?.focus?.();
}
const change = (what, command, args, after) => run(what, async () => {
  notice(`${what}: ${await S.unit.ctl(command, args)}`);
  await after?.();
  await refresh();
}, { writes: true });
/** Mods need a moment before they report. */
const settle = async () => { progress("Waiting for the mods to report"); await sleep(B.settle ?? 3000); };

function ask(title, text, yes) {
  const d = $("ask");
  $("ask-title").textContent = title; $("ask-text").textContent = text; $("ask-yes").textContent = yes;
  d.returnValue = "";
  d.showModal(); $("ask-no").focus();
  return new Promise((ok) => d.addEventListener("close", () => ok(d.returnValue === "yes"), { once: true }));
}

const BATTERY_MS = 45000;       // root ADB was checked healthy 31 s after the start on one O4 Pro, 39 and 42 s on another
/** Root is off: how may the page look? One window with both ways. "root" = temporary root; a USB device = the unit after its start from
 *  the battery, which the page follows by the plug alone; null = not at all. */
function askCheck() {
  const d = $("check"), box = $("check-root"), old = S.unit.usb, wait = B.batteryMs ?? BATTERY_MS;
  let step = 1, end = 0, picked = null, others = null, busy = false, result = null;
  const draw = () => {
    show("check-choice", step === 1); show("battery", !box.checked); show("check-yes", box.checked); show("battery-pick", step === 3); show("battery-demo", step === 1 && !box.checked && !!B.simulateBattery);
    for (let i = 1; i <= 4; i++) { const li = $(`battery-${i}`), now = i === step || (step === 3 && i === 2); li.className = i < step && !now ? "done" : now ? "now" : ""; }
  };
  const say = (t) => { if ($("battery-wait").textContent !== t) $("battery-wait").textContent = t; };
  const look = async () => {
    if (busy || box.checked) return; busy = true;
    try {
      const all = await B.present(); others ??= all.filter((x) => x !== old);      // goggles, a second unit: never touch them
      const here = picked && all.includes(picked) ? picked : all.find((x) => !others.includes(x));
      if (step === 1) { if (here) say("Waiting for you to unplug USB."); else { step = 3; draw(); } }
      if (step === 3) { if (here) { step = 4; end = Date.now() + wait; draw(); } else say("USB is unplugged. Now the battery, then USB again."); }
      if (step === 4) {
        const left = Math.ceil((end - Date.now()) / 1000);
        if (left > 0) say(`The unit is back. Checking in ${left} s. Leave battery and USB in.`);
        else if (here) { result = here; d.close("yes"); } else { say("Waiting for the unit on USB."); show("battery-pick", true); }
      }
    } finally { busy = false; }
  };
  box.checked = false; box.onchange = draw; draw(); say(""); d.returnValue = "";
  $("check-no").onclick = () => d.close(""); $("check-yes").onclick = () => { result = "root"; d.close("yes"); };
  $("battery-demo").onclick = () => B.simulateBattery();
  $("battery-pick").onclick = async () => { try { picked = await B.pick(); others = (others ?? []).filter((x) => x !== picked); } catch { say("No unit was chosen. Is USB plugged in? Then try again."); } };
  const timer = setInterval(look, 250); look(); d.showModal(); box.focus();
  return new Promise((ok) => d.addEventListener("close", () => { clearInterval(timer); ok(d.returnValue === "yes" ? result : null); }, { once: true }));
}

// --- the unit comes back as a new USB device ---
const RETRIES = 8;              // seconds of quiet waiting before asking for a click
async function finder(old) {
  let missed = 0;
  const others = (await B.present()).filter((d) => d !== old);      // goggles, a second unit: never touch them
  const look = async () => {
    const all = (await B.present()).filter((d) => !others.includes(d));
    return all.find((d) => old.serialNumber && d.serialNumber === old.serialNumber) ?? all[0] ?? null;
  };
  return async () => {
    const d = await look();
    if (d) { if (S.busy) S.busy.seen = true; return d; }
    progress("Waiting for the unit to come back over USB");
    if (++missed < RETRIES) return null;
    // only a click may ask for a permission; meanwhile keep looking
    const got = await new Promise((ok, no) => {
      const timer = setInterval(() => look().then((x) => x && ok(x), () => {}), 1000);
      S.grant = { ok, no, end: () => clearInterval(timer) }; render(); $("grant-pick").focus();
    }).finally(() => { S.grant?.end(); S.grant = null; render(); });
    if (S.busy) S.busy.seen = true;
    return got;
  };
}
async function openRoot() {
  const u = S.unit, had = B.hasAdb(u);
  try { await u.openAdb({ again: await finder(u.usb), onProgress: progress }); }
  catch (e) { await dropUnit(); throw e; }              // the old USB connection is closed by now
  S.root = true; S.noRoot = false; note(had ? "Root was on already" : "Temporary root is on"); render();
  progress("Reading the state"); await refresh();
}

/** Installs or updates with the chosen mods, starts and watches them. `boot`: what boot start should be afterwards; null = the recommended. */
async function setUp(what, boot) {
  const lost = onUnit().filter((m) => !S.bundle.mods.some((x) => x.id === m.id)).map((m) => m.id);
  if (lost.length && !await ask("Remove mods?", `This site does not have ${lost.join(", ")}. The update removes ${lost.length > 1 ? "them" : "it"} from the unit.`, "Update anyway")) return;
  await run(what, async () => {
    if (!S.root) await openRoot();
    syncPicks();                    // the unit may turn out to have mods already
    const here = S.status.mods.filter((m) => !S.bundle.mods.some((x) => x.id === m.id));
    if (here.length && !lost.length) throw new Error(`Mods that this site does not have are on the unit: ${here.map((m) => m.id).join(", ")}. Nothing was changed. Press the button again to go on without them.`);
    const r = await B.setup(S.unit, S.bundle, async () => { progress("Loading the files from this site"); return B.bundle(); }, { mods: [...S.picked], boot, onProgress: progress, ...B.timing }), usb = r.usbOnly;
    progress("Reading the state"); await refresh(); S.pickedFor = null;
    track("setup_finished", { core_mod: r.release, boot_start: r.boot, power: usb ? "USB only" : "battery" });
    notice(`${r.installed ? `The free04 Core Mod ${r.release} is installed` : `The free04 Core Mod ${r.release} was up to date`}. ` + {
      on: usb ? "It starts by itself at every power-on from the battery. You can unplug USB." : "It runs, and starts by itself at every power-on. You can unplug USB.",
      once: `${usb ? "It" : "It runs, and"} is queued for the next power-on ${usb ? "from the battery " : ""}only${S.unit.support.persistent === "tested" ? "." : `: on firmware ${S.unit.firmware} no more was tested.`}`,
      off: usb ? "Boot start is off: on USB power only it does not run, and the next power-on is stock." : "It runs until the next power-off. Boot start is off.",
    }[r.boot]);
  }, { writes: true });
}

/** Connects to a chosen device and asks for model and firmware; turns nothing on. */
async function meet(usb) {
  progress("Asking the unit what it is");
  if (S.unit) await dropUnit();
  S.unit = await B.connect(usb);
  if (!S.unit.id) { const { why } = S.unit.support; await dropUnit(); throw new Error(why); }
  const { support, id, firmware } = S.unit;
  note(support.ok ? `Connected: ${support.model.name}, firmware ${firmware}` : `Connected: ${id ?? "unknown device"}, firmware ${firmware ?? "unknown"}, not supported`);
  track("unit_connected", { unit_model: support.model?.name ?? id, unit_firmware: firmware ?? "unknown", supported: support.ok ? "yes" : "no" });
  const fw = advice(); if (fw?.state === "older") note(`Firmware ${fw.recommended} is recommended for this unit`);
}

// --- actions, by data-act ---
const ACTIONS = {
  connect: () => run("Choose the unit in the browser’s list", async () => {
    await meet(await B.pick());
    const { support } = S.unit;
    // Without root nobody can see what is installed, and on USB power only root is always off at first. Turning it on is the
    // user's choice. On unknown firmware nothing is turned on, but where root runs already, log, boot start off and uninstall stay in reach.
    if (support.ok && !B.hasAdb(S.unit)) {
      progress("Waiting for your choice"); const how = await askCheck();
      if (how === null) { await dropUnit(); notice("Disconnected. Nothing was changed."); return; }
      track("check_choice", { choice: how === "root" ? "temporary root" : "battery" });
      note(how === "root" ? "Allowed: temporary root" : "Checked with the battery");
      if (how !== "root") {
        await dropUnit(); await meet(how);
        if (S.unit.support.ok && !B.hasAdb(S.unit)) {
          S.noRoot = true; notice("Root is still off. If the unit started from its battery, free04 is not running on it: it is not installed, its boot start is off or paused, or it left out this one start because the last one lost power. To look inside, connect again and allow temporary root."); return;
        }
      }
    }
    if (S.unit.support.model && (S.unit.support.ok || B.hasAdb(S.unit))) { progress("Checking what is installed"); await openRoot(); }
  }),
  refresh: () => run("Reading the state", refresh),
  auto: () => setUp("Setting up", null),
  install: () => setUp("Installing", "off"),
  "mods-update": () => { const s = S.status; return setUp("Updating the mods", s.update || !s.enabled ? "off" : s.bootstart ? "on" : s.hook === "ours" ? "once" : "off"); },
  disconnect: () => run("Disconnecting", async () => { await dropUnit(); notice("Disconnected. The unit keeps running as it is."); }),
  bundle: loadInfo,

  "boot-on": async () => {
    if (S.unit.support.persistent !== "tested" && !await ask("Not tested on this firmware",
      `On ${S.unit.support.model.name} firmware ${S.unit.firmware}, only a single start was tested so far, not boot start at every power-on. “Next power-on only” is the safer choice.`, "Turn boot start on anyway")) return;
    await change("Boot start on", "boot-on");
  },
  "boot-once": () => change("Boot start for the next power-on only", "boot-once"),
  "boot-off": () => change("Boot start off", "boot-off"),
  "mods-on": () => change("Starting the mods", "mods-on", [], settle),
  "update-on": async () => {
    if (await ask("Turn on update mode?", "free04 stays queued across the firmware update and the mods stay off until you install again. If the new firmware is not supported yet, this page refuses the unit until it is.", "Turn on update mode"))
      await change("Update mode", "update-on");
  },
  rollback: async () => {
    if (await ask("Go back one release?", `From ${S.status.current} to ${S.status.previous}, with the mods that release had.`, "Go back"))
      await change("Going back one release", "rollback", [], S.status.mods_on ? settle : null);
  },
  reset: () => change("Clearing the failure counts", "reset"),
  reboot: async () => {
    const b = boot(S.status);
    if (!await ask("Restart the unit?", `The USB connection ends. Boot start: ${b.text}`, "Restart")) return;
    await run("Restarting the unit", async () => {
      await S.unit.ctl("reboot"); await dropUnit();
      notice("The unit restarts. Give it about a minute, then connect again.");
    }, { writes: true });
  },
  uninstall: async () => {
    if (!await ask("Uninstall free04?", "This stops the mods, takes the command out of DJI’s start hook and deletes /data/free04 with everything in it.", "Uninstall")) return;
    await run("Uninstalling", async () => {
      await S.unit.ctl("uninstall");
      progress("Waiting until the files are gone. Keep the unit powered");
      let left = true;
      for (let i = 0; i < 20 && left; i++) { await sleep(1000); left = await S.unit.isInstalled(); }
      if (left) throw new Error("The unit answered “uninstalled”, but /data/free04 is still there.");
      await refresh();
      notice("free04 is removed. Do a full power-off (battery and USB) to have the stock unit back.");
    }, { writes: true });
  },
  log: () => run("Reading the log", async () => { S.log = await S.unit.log(200); }),
  report: () => run("Collecting diagnostics", async () => {
    const page = [`Tinkairunit${demo ? " SIMULATION" : ""}, web version ${WEB}`, `free04 Core Mod on this site: ${S.bundle?.release ?? S.bundleError}`, location.origin + location.pathname, `opened ${opened}`, navigator.userAgent, `secure ${isSecureContext}, WebUSB ${!!navigator.usb}, language ${navigator.language}`, `parts on this site: ${S.bundle?.mods.map((m) => `${m.id} ${m.version}`).join(", ") ?? "?"}`].join("\n");
    const files = await collect({ unit: S.unit, status: S.status, usb: await B.usbInfo().catch(() => []), dji: $("report-dji").checked, onProgress: progress, host: { "host/page.txt": page, "host/history.txt": trace.join("\n") } });
    progress("Packing the file", 1);
    save(await zip(files), "application/zip", "diagnostics", "zip");
    notice(`Diagnostics saved: ${files.length} files.${S.root ? "" : " Without root it has no logs of the unit."}`);
  }),
};

async function loadInfo() {
  S.bundle = null; S.bundleError = null;
  try { S.bundle = await B.bundleInfo(); S.pickedFor = null; } catch (e) { S.bundleError = e.message; }
  render();
}

const advice = () => S.unit && firmwareAdvice(B.devices, S.unit.id, S.unit.build);
const opened = new Date().toISOString();
function save(data, type, what, ending) {
  const a = el("a", { href: URL.createObjectURL(new Blob([data], { type })), download: `${demo ? "SIMULATION-" : ""}tinkairunit-${what}-${new Date().toISOString().slice(0, 19).replace(/\D/g, "-")}.${ending}` });
  a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 10000);
}

// --- what is allowed right now ---
/** Ticks a mod with everything it needs, or unticks it with everything that needs it. */
function pick(id, on) {
  const mod = S.bundle?.mods.find((m) => m.id === id);
  if (!mod || S.picked.has(id) === on) return;
  if (on) { S.picked.add(id); for (const r of mod.requires) pick(r, true); }
  else { S.picked.delete(id); for (const m of S.bundle.mods) if (m.requires.includes(id)) pick(m.id, false); }
}
const ALLOWED = {
  connect: () => !B.missing,
  refresh: () => S.root, disconnect: () => !!S.unit,
  install: () => !!S.bundle && S.ack && S.unit.support.ok,
  "mods-update": () => !!S.changes && S.ack && S.unit.support.ok && !paused(S.status),
  auto: () => !!S.bundle && S.ack && S.unit.support.ok && !paused(S.status) && !allDone(),
  "boot-on": () => S.unit.support.ok && startKnown(), "boot-once": () => S.unit.support.ok && startKnown(), "update-on": () => S.unit.support.ok && normalStart() && !S.status.update,
  "boot-off": () => S.status.enabled || S.status.hook === "ours",
  "mods-on": () => !S.status.update,
  rollback: () => !!S.status.previous,
};

// --- drawing ---
function renderBusy() {
  const b = S.busy, bar = $("working-bar");
  show("working", !!b); if (!b) return;
  $("working-text").textContent = `${b.text.replace(/[.…]$/, "")}…`;
  if (b.part === null) bar.removeAttribute("value"); else bar.value = b.part;
}
/** Rebuilds a list only when its data changed, so the keyboard focus survives. */
function list(id, data, build) {
  const key = JSON.stringify(data), box = $(id);
  if (box.dataset.key !== key) { box.dataset.key = key; box.replaceChildren(...build()); }
}
const modName = (id) => S.bundle?.mods.find((m) => m.id === id)?.name ?? id;

/** What is ticked for the unit. Starts with what it has, or on a new unit with the default choice. */
function syncPicks() {
  const s = S.status, here = onUnit().map((m) => m.id), key = JSON.stringify([!!s?.installed, here, S.bundle?.release, S.unit?.id]);
  if (!S.bundle || !S.unit || S.pickedFor === key) return;
  S.pickedFor = key; S.picked = new Set(setupMods(S.bundle, S.unit.id, s));
}
const core = (m) => isCore(S.bundle, m, S.unit.id);

function renderMods(s) {
  const ready = s.installed, site = S.bundle?.mods ?? [], unit = onUnit(), here = unit.map((m) => m.id), extra = unit.filter((m) => S.bundle && !site.some((x) => x.id === m.id));
  show("o4mod", s.o4mod);
  show("bundle-problem", !!S.bundleError); $("bundle-problem-text").textContent = `The files to install could not be loaded. ${S.bundleError ?? ""}`;
  $("mods-now").textContent = ready && s.modfails >= maxFails() ? "The mods are paused after failed starts."
    : !site.length && !unit.length ? "This site has no mods right now. The base alone gives you root ADB."
    : "Core parts carry the messages and data that other mods use. They come with root and stay on. Root, core and mods are only active when the air unit boots up on battery power.";
  const state = (m) => usbOnly() && m.on && m.state === "stopped" ? "" : `, ${MOD_STATE[m.state] ?? m.state}`;      // on USB power only no mod runs: said once, above
  const rows = [...site.map((m) => ({ m, id: m.id, name: m.name, on: unit.find((x) => x.id === m.id), want: S.picked.has(m.id), core: core(m) })), ...(S.bundle ? extra : unit).map((u) => ({ id: u.id, name: u.id, on: u, want: false, gone: true, core: false }))].sort((a, b) => b.core - a.core);
  list("mods", [rows, ready, usbOnly(), s.mods_on, S.unit.id], () => rows.map(({ m, id, name, on, want, core, gone }) => {
    const now = on ? want || gone && !S.bundle ? `Installed${state(on)}` : gone ? "Installed. Not on this site: the next update removes it" : "Will be uninstalled" : want ? "Will be installed" : "Not installed";
    const button = (textContent, onclick, label = `${textContent} ${name}`) => el("button", { type: "button", textContent, ariaLabel: label, onclick }), buttons = [];
    if (on && !on.on) buttons.push(button("Turn on", () => change(`${name} on`, "mod-on", [id], S.status.mods_on ? settle : null)));
    if (!core && !gone) buttons.push(button(on ? want ? "Uninstall" : "Keep" : want ? ready ? "Undo" : "Leave out" : "Install", () => { pick(id, !want); render(); [...$("mods").querySelectorAll("li")].find((l) => l.dataset.id === id)?.querySelector("button:last-of-type")?.focus(); }));
    const li = el("li", {}, el("div", {}, el("strong", { textContent: m ? `${name} ${m.version}` : name }), core ? el("span", { className: "tag", textContent: "Core" }) : "", el("span", { className: "small", textContent: `${now}.` }),
      m ? el("span", { className: "small", textContent: `${m.summary ?? ""}${m.requires.length ? ` Needs: ${m.requires.map(modName).join(", ")}.` : ""}${proven(S.bundle, m, S.unit.id) ? "" : ` Not tested on the ${S.unit.support.model.name} yet.`}` }) : ""), el("div", { className: "row" }, ...buttons));
    li.dataset.id = id; li.classList.toggle("changes", ready && !!on !== want && !gone); return li;
  }));
  for (const b of $("mods").querySelectorAll("button")) b.disabled = !!S.busy;
  const add = [...S.picked].filter((id) => !here.includes(id)), gone = here.filter((id) => !S.picked.has(id)), newer = !!S.latest && s.current !== S.latest;
  S.changes = ready && !!S.bundle && (add.length > 0 || gone.length > 0 || newer);
  $("pick-diff").textContent = !ready || !S.bundle ? "" : [add.length && `Installs ${words(add.map(modName))}.`, gone.length && `Uninstalls ${words(gone.map(modName))}.`, newer && "Brings the free04 Core Mod and all mods to the version of this site."].filter(Boolean).join(" ") || "Everything is up to date. Nothing to install.";
  show("mods-ack", S.changes); show("mods-update", ready);
  show("mods-start", ready && !s.update && !usbOnly() && unit.length > 0 && (!s.mods_on || s.modfails >= maxFails() || unit.every((m) => ["stopped", "off"].includes(m.state))));
}

const words = (l) => l.length < 2 ? l.join("") : `${l.slice(0, -1).join(", ")} and ${l.at(-1)}`;
function renderAuto(s) {
  const u = S.unit, mods = S.bundle ? setupMods(S.bundle, u.id, s) : [], key = JSON.stringify([S.bundle?.release, S.bundle?.files, mods]);
  if (S.bundle && S.latestFor !== key) { S.latestFor = key; S.latest = null; releaseName(S.bundle, mods).then((r) => { if (S.latestFor === key) { S.latest = r; render(); } }); }
  const old = s?.installed && S.latest && s.current !== S.latest, done = allDone(), tested = u.support.persistent === "tested";
  $("auto-title").textContent = done ? "The free04 Core Mod is up to date" : old ? "Update the free04 Core Mod" : s?.installed ? "Finish the setup" : "One click: root that stays, with the free04 Core Mod";
  $("auto-text").textContent = done ? usbOnly() ? `${s.current} is installed. Its mods start when the battery powers the unit. Nothing to do here.` : `${s.current} runs and starts by itself. Nothing to do here.` : old ? `On the unit: ${s.current}. On this site: ${S.latest}. The button` : "The button";
  show("auto-list", !done); show("auto-root", !S.root); show("auto-ack", !done); show("auto-fail", !done); show("auto-button", !done); $("auto-mods").textContent = words([...S.picked].map(modName)) || "no mods";
  $("auto-watch").textContent = usbOnly() ? "switches it on; it first runs when the battery powers the unit," : "starts it and watches it for 10 seconds (on USB power only it first runs with the battery),";
  $("auto-boot").textContent = tested ? "and only then turns boot start on, for every power-on." : `and only then queues it for the next power-on. Only a single start was tested on firmware ${u.firmware}.`;
  const skipped = (S.bundle?.mods ?? []).filter((m) => m.default && !proven(S.bundle, m, u.id) && !S.picked.has(m.id)).map((m) => m.name);
  show("auto-lost", !done && (skipped.length > 0 || paused(s)));
  $("auto-lost").textContent = paused(s) ? "Paused after failed starts. Read the log, then clear the failure counts under Maintenance." : `Left out, because not tested on the ${u.support.model.name} yet: ${words(skipped)}.${mods.includes("link") ? "" : " Without the Goggles link nothing reaches the goggles."} You can add them below.`;
  $("auto-button").textContent = done ? "Up to date" : old ? "Update" : s?.installed ? "Finish the setup" : "Install persistent root and Core Mod";
  show("auto-card", u.support.ok);
}

function renderReady(s) {
  const b = boot(s);
  $("next").textContent = nextStep(s);
  $("boot-now").textContent = b.text;
  const why = !S.unit.support.ok ? null : !startKnown() ? "The unit does not say how it was started, so boot start can’t be turned on now."
    : S.unit.support.persistent !== "tested" ? "On this firmware only “Next power-on only” was tested so far." : null;
  show("boot-note", !!why); $("boot-note").textContent = why ?? "";
  for (const k of ["boot-on", "boot-once", "boot-off"]) document.querySelector(`.choices [data-act=${k}]`).setAttribute("aria-pressed", b.key === k);
  $("rollback-text").textContent = s.previous ? `Now ${s.current}, before that ${s.previous}.` : "There is no earlier release on the unit.";
  $("reset-text").textContent = `Failed starts: ${s.fails}. Failed mod starts: ${s.modfails}.`;
  show("log", S.log !== null); $("log").textContent = S.log ?? "";
}

/** Does root come back at every power-on? Independent of how it was turned on this time. */
const stays = (s) => !!s.installed && s.enabled && s.bootstart && s.fails < maxFails() && s.hook !== "foreign";
const gyro = (s) => S.gyro ?? (!s.installed ? "Install free04 and power with a battery to check" : normalStart() ? "Not read yet (comes from AU Stats)" : "Re-connect under battery power");
function renderState() {
  const u = S.unit, s = S.status, rows = [["Unit", u ? u.support.model?.name ?? u.id ?? "unknown" : "not connected"]];
  if (u) rows.push(["Firmware", `${u.firmware ?? "unknown"}, ${u.support.ok ? "supported" : "not supported"}`], ["Root", s ? stays(s) ? "Rooted, permanent" : "Rooted, temporary (until power-off)" : S.busy ? "checking…" : S.noRoot ? "Off after the battery start" : "not checked"]);
  if (s) rows.push(["free04 Core Mod", !s.installed ? "Not installed" : !S.latest || !u.support.ok ? s.current : `${s.current}, ${s.current === S.latest ? "up to date" : "update available"}`]);
  if (s?.installed) rows.push(["Boot start", boot(s).short], ["Mods", `${s.mods.length} installed`],
    ["Failed starts", `${s.fails} of ${maxFails()}`], ["Power", normalStart() ? "battery" : usbOnly() ? "USB only" : "unknown"]);
  if (s?.o4mod) rows.push(["Other tools", "o4mod is present"]);
  if (s) rows.push(["Gyro", gyro(s)]);
  $("state").replaceChildren(...rows.flatMap(([k, v]) => [el("dt", { textContent: k }), el("dd", { textContent: v })]));
  $("summary").textContent = (demo ? "Simulation: " : "") + (u ? rows.slice(0, 1).concat(rows.filter(([k]) => ["Root", "free04 Core Mod"].includes(k))).map(([k, v]) => k === "Unit" ? v : k === "Root" ? (/rooted/i.test(v) ? "" : "root ") + v.toLowerCase() : `${k} ${v}`).join(", ") : "no unit connected");
}

function renderFirmware() {
  const a = advice(), u = S.unit, on = a?.state === "older" || (a?.state === "newer" && !u.support.ok);
  show("firmware-card", on); if (!on) return;
  const old = a.state === "older", name = u.support.model.name;
  $("firmware-title").textContent = old ? `Recommended: DJI firmware ${a.recommended}` : "This firmware is newer than the ones tested";
  $("firmware-text").textContent = old ? `This unit has ${u.firmware}. ${a.recommended} is the newest firmware tested on the ${name}, so update before you go on.${!u.support.ok ? "" : u.support.persistent === "tested" ? " The setup was also tested on the firmware you have, so you may skip this." : " On the firmware you have, free04 can only be queued for one power-on at a time."}`
    : `This unit has ${u.firmware}. The newest one tested on the ${name} is ${a.recommended}. Nothing is installed on untested firmware. The diagnostics below help to add it.`;
  show("firmware-how", old); show("firmware-mode", !!S.status?.installed);
  for (const e of document.querySelectorAll(".firmware-want")) e.textContent = a.recommended;
}

function render() {
  syncPicks();
  const now = step(), at = ["connect", "root", "install", "ready"].indexOf({ unsupported: "connect", unread: "root" }[now] ?? now);
  [...$("path").children].forEach((li, i) => { li.classList.toggle("done", i < at); if (i === at) li.setAttribute("aria-current", "step"); else li.removeAttribute("aria-current"); });
  for (const s of document.querySelectorAll("[data-on]")) s.hidden = !s.dataset.on.split(" ").includes(now);
  show("source", now !== "ready" && now !== "unsupported"); show("risk", now !== "ready" && now !== "unsupported"); show("grant", !!S.grant);
  if (now === "unsupported") $("unsupported-why").textContent = S.unit.support.why;
  show("new-firmware", !!S.unit && S.root && !S.unit.support.ok);
  if (S.unit && !S.unit.support.ok) $("new-firmware").textContent = `${S.unit.support.why}. Nothing can be installed on it. You can still read the log, turn boot start off and uninstall.`;
  if (["root", "install", "ready"].includes(now)) renderAuto(S.status);
  if (S.status) renderMods(S.status);
  if (now === "ready") renderReady(S.status);
  renderFirmware(); $("report-scope").textContent = S.root ? "It holds what this page did, the USB list, and the unit’s state, logs and processes." : "Now it holds what this page did and the USB list. With root on, it also holds the unit’s logs.";
  renderState(); renderBusy();
  for (const b of document.querySelectorAll("[data-act]")) b.disabled = !!S.busy || (!b.closest("[hidden]") && ALLOWED[b.dataset.act]?.() === false);
  for (const a of document.querySelectorAll("[data-ack]")) { a.checked = S.ack; a.disabled = !!S.busy; }
  for (const id of ["log-copy", "log-save"]) $(id).disabled = S.log === null;
}

// --- wiring ---
const logText = () => `${demo ? "SIMULATION, not a real unit\n" : ""}free04 log, ${new Date().toISOString()}\n${S.unit?.support.model?.name}, firmware ${S.unit?.firmware}, release ${S.status?.current}\n\n${S.log}\n`;

// --- usage, every 2 s while nothing else runs and the page is in view ---
const ago = (s) => s < 90 ? `${s} s` : `${Math.round(s / 60)} min`;
const size = (mb) => mb >= 1024 ? `${(mb / 1024).toFixed(1)} GB` : `${mb} MB`;
function renderUsage(u) {
  const rows = [], used = (name, v) => { if (v) rows.push([name, `${size(v[1] - v[0])} of ${size(v[1])}`, v[1] ? (v[1] - v[0]) / v[1] : 0]); };
  if (u?.cpu !== undefined) rows.push(["CPU", `${u.cpu} %`, u.cpu / 100]);
  used("Memory", u?.mem); used("App storage", u?.data); used(u?.reclast ? `Recordings, ${ago(u.recage)} ago` : "Recordings", u?.rec ?? u?.reclast);
  if (u?.temp !== undefined) rows.push(["Hottest sensor", `${u.temp} °C`, null]);
  if (u?.f4mem !== undefined) rows.push(["free04 and its mods", `${u.f4cpu ?? 0} % CPU, ${size(Math.round(u.f4mem / 1024))} memory${u.f4data === undefined ? "" : `, ${(u.f4data / 1024).toFixed(1)} MB storage`}`, null]);
  $("usage").replaceChildren(...rows.flatMap(([name, text, part]) => {
    const dd = el("dd", {}, text);
    if (part !== null) dd.append(el("progress", { max: 1, value: Math.min(1, Math.max(0, part)), ariaLabel: name }));
    return [el("dt", {}, name), dd];
  }));
  $("usage-note").textContent = !u ? usbOnly() ? "Readings come from AU Stats, which starts with the battery." : "No readings: AU Stats is not running."
    : u.data && u.data[0] < 16 ? `App storage is nearly full: ${size(u.data[0])} left for mods, settings and DJI’s own data. Remove a mod. Below 8 MB nothing can be installed.`
    : u.rec || u.reclast ? "" : "Recording storage can’t be read while USB is connected.";
}
async function watchUsage() {
  for (let on = false;; await sleep(on ? 2000 : 250)) {
    on = S.root && !!S.status?.installed; show("usage-card", on);
    if (!on || S.busy || document.hidden) continue;
    const unit = S.unit;
    try { const u = await unit.stats(); if (S.unit === unit) { renderUsage(u); if (u?.gyro !== undefined) { const chip = u.gyro_chip ?? `type ${u.gyro}`; if (S.gyro !== chip) { S.gyro = chip; renderState(); } } } } catch { /* unplugged: the page notices by itself */ }
  }
}

function wire() {
  for (const e of document.querySelectorAll(".win")) e.hidden = system !== "windows";
  document.addEventListener("click", (e) => {
    const a = e.target.closest?.('a[href^="#"]'), to = a && $(a.getAttribute("href").slice(1)); if (!to) return;
    e.preventDefault(); $("usb-help").open = true; to.scrollIntoView(); to.focus({ preventScroll: true });
  });
  addEventListener("error", (e) => remember(`PAGE ERROR: ${e.error?.stack ?? e.message}`)); addEventListener("unhandledrejection", (e) => remember(`PAGE ERROR: ${e.reason?.stack ?? e.reason}`));
  document.addEventListener("click", (e) => { const b = e.target.closest?.("[data-act]"); if (b && !b.disabled) ACTIONS[b.dataset.act](); });
  for (const a of document.querySelectorAll("[data-ack]")) a.onchange = () => { S.ack = a.checked; render(); };
  $("problem-close").onclick = () => problem(null);
  $("ask-yes").onclick = () => $("ask").close("yes"); $("ask-no").onclick = () => $("ask").close("");
  $("grant-pick").onclick = async () => { try { const d = await B.pick(); S.grant?.ok(d); } catch { /* list closed: keep waiting */ } };
  $("grant-cancel").onclick = () => S.grant?.no(new Error("You stopped waiting. Root may be on already: connect again to see, or do a full power-off."));
  $("log-copy").onclick = async () => {
    try { await navigator.clipboard.writeText(logText()); note("Log copied"); }
    catch { getSelection().selectAllChildren($("log")); note("The browser refused to copy. The log is selected: copy it by hand", true); }
  };
  $("log-save").onclick = () => {
    save(logText(), "text/plain", "log", "txt");
  };
  addEventListener("beforeunload", (e) => { if (S.busy?.writes) e.preventDefault(); });
  // while something runs, run() notices the loss itself
  B.onUnplug(async (device) => {
    if (S.busy || device !== S.unit?.usb) return;
    await dropUnit(); render(); notice("The unit was unplugged or lost power. If the battery stayed on, root may still be on: connect again to see.");
  });
}

try {
  B = demo ? (await import("./demo.js")).backend : (await import("./usb.js")).backend;
  if (demo) { document.title = "SIMULATION: Tinkairunit"; document.body.classList.add("is-demo"); show("demo", true); B.controls($("case"), $("demo-unplug")); }
  show("no-usb", !!B.missing); $("no-usb").textContent = B.missing ?? "";
  $("supported").replaceChildren(...Object.values(B.devices.models).map((m) => el("li", {}, el("strong", { textContent: m.name }), ": ",
    Object.values(m.firmware).map((f) => f.label + (f.persistent === "tested" ? "" : " (boot start at every power-on not tested)")).join(", "))));
  $("web-version").textContent = WEB; show("counted", !!MEASUREMENT_ID); show("uncounted", !MEASUREMENT_ID); startAnalytics(WEB, { demo });
  wire(); watchUsage(); render();
  await loadInfo();
  $("release").textContent = `free04 Core Mod ${S.bundle?.release ?? ""}`.trim();
} catch (e) {
  console.error(e);
  $("summary").textContent = "The page could not start.";
  problem({ title: "The page could not start", text: String(e.message), tips: ["The folder lib/ may be missing or incomplete. It comes from node tools/build.js and must be uploaded with the page."] });
}
