#!/usr/bin/env node
// SPDX-License-Identifier: AGPL-3.0-or-later
// free04 from a terminal: the same library as the web page, over the `usb` package's WebUSB interface.
import { readFile, writeFile } from "node:fs/promises";
import { dirname, join } from "node:path";
import { createInterface } from "node:readline/promises";
import { fileURLToPath } from "node:url";
import { collect, zip } from "../core/report.js";
import { Unit, COMMANDS, loadBundle, defaultMods, withCore, setup } from "../core/unit.js";

const root = join(dirname(fileURLToPath(import.meta.url)), ".."), [cmd = "help", ...rest] = process.argv.slice(2);
const flags = Object.fromEntries(rest.filter((a) => a.startsWith("--")).map((a) => { const [k, v = true] = a.slice(2).split("="); return [k, v]; })), args = rest.filter((a) => !a.startsWith("--"));
const usage = `free04 <command> [--serial=<USB serial>] [--yes]

  info                 model and firmware (changes nothing)
  root                 root ADB until power-off
  setup                all in one: root, install or update the free04 Core Mod, start it, boot start on
  install [--mods=a,b] install the base, its core parts and mods (default: the bundle's default mods); boot start stays off
  status, log [lines]
  diag                 state, storage, processes and all logs as one text (changes nothing)
  report [file.zip]    the same with system state and DJI's own logs, for a problem report (--no-dji leaves those out)
  stats [seconds]      CPU, memory and storage, live (needs the AU Stats mod)
${Object.entries(COMMANDS).map(([k, v]) => `  ${k.padEnd(20)} ${v}`).join("\n")}`;
if (!["info", "root", "setup", "install", "status", "log", "stats", "diag", "report"].includes(cmd) && !COMMANDS[cmd]) { console.log(usage); process.exit(cmd === "help" ? 0 : 2); }

let WebUSB; try { ({ WebUSB } = await import("usb")); } catch { console.error("The usb package is missing: run npm install"); process.exit(1); }
const devices = JSON.parse(await readFile(join(root, "contract", "devices.json"))), bus = new WebUSB({ allowAllDevices: true });
const list = async () => (await bus.getDevices()).filter((d) => d.vendorId === devices.usb.vendorId && (!flags.serial || d.serialNumber === flags.serial));
const sure = async (q) => { if (flags.yes) return; const r = createInterface({ input: process.stdin, output: process.stdout }), a = await r.question(`${q} Type yes: `); r.close(); if (a.trim() !== "yes") { console.log("Nothing done."); process.exit(0); } };

let unit;
try {
  const found = await list();
  if (found.length !== 1) throw new Error(found.length ? "More than one DJI device: unplug the others, or give --serial" : "No DJI device found");
  const serial = found[0].serialNumber;
  unit = await Unit.connect(found[0], { devices });
  console.log(`${unit.support.model?.name ?? unit.id ?? "Unknown device"}, firmware ${unit.firmware ?? "?"}: ${unit.support.ok ? "supported" : unit.support.why}`);
  if (cmd !== "info") {
    await unit.openAdb({ again: async () => (await list()).find((d) => d.serialNumber === serial) ?? null, onProgress: (t) => console.log(t) });
    if (cmd === "root") console.log("Root ADB is on until power-off.");
    else if (cmd === "status") console.log(await unit.status());
    else if (cmd === "stats") for (const end = Date.now() + 1000 * (+args[0] || 0);; await new Promise((r) => setTimeout(r, 2000))) {
      const s = await unit.stats(); if (!s) throw new Error("No readings: the AU Stats mod is not running");
      const used = (v) => v ? `${v[1] - v[0]} of ${v[1]} MB` : "not mounted";
      console.log(`cpu ${s.cpu} %  memory ${used(s.mem)}  apps and mods ${used(s.data)} (free04 ${s.f4data} KB)  recordings ${s.reclast ? `${used(s.reclast)} (${s.recage} s ago)` : used(s.rec)}  ${s.temp ?? "?"} °C  free04: ${s.f4cpu} % cpu, ${s.f4mem} KB`);
      if (Date.now() >= end) break;
    }
    else if (cmd === "report") {
      const name = args[0] ?? `free04-diagnostics-${new Date().toISOString().slice(0, 19).replace(/\D/g, "-")}.zip`, status = await unit.status().catch((e) => ({ error: e.message }));
      const files = await collect({ unit, status, usb: found, dji: !flags["no-dji"], host: { "host/cli.txt": `node ${process.version} ${process.platform}` }, onProgress: (t) => console.log(t) });
      await writeFile(name, await zip(files)); console.log(`${name}: ${files.length} files. It can hold identifiers: do not post it in public.`);
    }
    else if (cmd === "diag") console.log(await unit.diag());
    else if (cmd === "log") console.log(await unit.log(args[0] ? +args[0] : 80));
    else if (cmd === "setup") {
      await sure("This installs or updates the free04 Core Mod in /data/free04 on the unit, starts it, and turns boot start on. A modified unit can fail for good.");
      const bundle = await loadBundle((p) => readFile(join(root, "out", "bundle", p))), r = await setup(unit, bundle, () => bundle, { onProgress: (t) => console.log(t) });
      console.log(`${r.release} ${r.installed ? "installed" : "was installed already"}. ${{ on: "Boot start is on.", once: "Queued for the next power-on only: no more was tested on this firmware." }[r.boot]}${r.usbOnly ? " The mods first run at the next start from the battery." : ""}`);
    } else if (cmd === "install") {
      const bundle = await loadBundle((p) => readFile(join(root, "out", "bundle", p)));
      const mods = withCore(bundle, unit.id, flags.mods === undefined ? defaultMods(bundle, unit.id) : String(flags.mods).split(",").filter((m) => m && m !== "true"));
      await sure(`This writes free04 (${mods.join(", ") || "no mods"}) to /data/free04 on the unit. A modified unit can fail for good.`);
      console.log((await unit.install(bundle, { mods, onProgress: (t) => console.log(t) })).text);
    } else {
      if (["boot-on", "boot-once", "update-on", "uninstall", "reboot"].includes(cmd)) await sure(`${COMMANDS[cmd]}.`);
      console.log(await unit.ctl(cmd, args));
    }
  }
} catch (e) { console.error(`Error: ${e.message}`); process.exitCode = 1; }
await unit?.close().catch(() => {});
process.exit();
