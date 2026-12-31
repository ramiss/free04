// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench only: node tools/hw/run.mjs <imutest program> <arguments>   stops the mods, runs the test, starts the mods again.
import { WebUSB } from "usb"; import { readFileSync } from "node:fs"; import { Unit } from "../../core/unit.js";
const at = (p) => new URL(p, import.meta.url), devices = JSON.parse(readFileSync(at("../../contract/devices.json"))), bus = new WebUSB({ allowAllDevices: true });
const find = async () => (await bus.getDevices()).find((d) => d.vendorId === devices.usb.vendorId), [prog, ...args] = process.argv.slice(2), T = "/data/free04/run/hw";
const u = await Unit.connect(await find(), { devices }); await u.openAdb({ again: find });
const live = args[0] === "live";      // the mods go on: the test has an address of its own
if (!live) console.log(await u.ctl("mods-off"));
try {
  await u.adb.exec(`mkdir -p ${T}`); await u.adb.push(`${T}/ctl.sh`, readFileSync(at("ctl.sh")), 0o600); await u.adb.push(`${T}/imutest`, readFileSync(prog), 0o600);
  console.log(await u.ctl(args[0], args.slice(1), { dir: T, ms: 50000 }));
} catch (e) { console.log("FAILED:", e.message); }
finally { await u.adb.exec(`rm -rf ${T}`); if (!live) console.log(await u.ctl("mods-on")); await u.close(); process.exit(); }
