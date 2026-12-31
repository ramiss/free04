// SPDX-License-Identifier: AGPL-3.0-or-later
// Bench only: node tools/hw/tap/run.mjs <script> "<arguments>" [files...]   runs one script on the unit in dji_services
import { WebUSB } from "usb"; import { readFileSync } from "node:fs"; import { basename } from "node:path"; import { Unit } from "../../../core/unit.js";
const devices = JSON.parse(readFileSync(new URL("../../../contract/devices.json", import.meta.url))), bus = new WebUSB({ allowAllDevices: true });
const find = async () => (await bus.getDevices()).find((d) => d.vendorId === devices.usb.vendorId), [script, arg, ...files] = process.argv.slice(2), T = "/data/free04/run/hw";
const u = await Unit.connect(await find(), { devices }); await u.openAdb({ again: find });
try {
  await u.adb.exec(`mkdir -p ${T}`); await u.adb.push(`${T}/ctl.sh`, readFileSync(script), 0o600);
  for (const f of files) await u.adb.push(`${T}/${basename(f)}`, readFileSync(f), 0o600);
  console.log(await u.ctl(arg.split(" ")[0], arg.split(" ").slice(1), { dir: T, ms: 45000 }));
} catch (e) { console.log("FAILED:", e.message); }
await u.adb.exec(`rm -rf ${T}`); await u.close(); process.exit();
