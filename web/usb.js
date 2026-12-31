// SPDX-License-Identifier: AGPL-3.0-or-later
// The real unit: WebUSB, the free04 library and the bundle on this site. demo.js offers the same.
import { Unit, loadBundle, setup } from "./lib/unit.js";
import { findAdbInterface } from "./lib/adb.js";

const url = (path) => new URL(path, import.meta.url);
async function get(path, version) {
  const u = url(path.split("/").map(encodeURIComponent).join("/"));
  if (version) u.searchParams.set("v", version);
  const r = await fetch(u, { cache: "no-cache" }).catch(() => { throw new Error(`This site could not be reached (${path}).`); });
  if (!r.ok) throw new Error(`This site did not deliver ${path} (HTTP ${r.status}). Is everything uploaded, and does the web host allow this file?`);
  return new Uint8Array(await r.arrayBuffer());
}
const json = async (path) => JSON.parse(new TextDecoder().decode(await get(path)));

const devices = await json("lib/devices.json");
const vendorId = devices.usb.vendorId;

export const backend = {
  devices, setup,
  missing: !globalThis.isSecureContext ? "WebUSB needs HTTPS. Open this page with https:// in the address."
    : !navigator.usb ? "This browser has no WebUSB. Use Chrome or Edge on a computer, or Chrome on Android." : null,
  pick: () => navigator.usb.requestDevice({ filters: [{ vendorId }] }),
  present: async () => (await navigator.usb.getDevices()).filter((d) => d.vendorId === vendorId),
  async connect(usb) {
    try { return await Unit.connect(usb, { devices }); }
    catch (e) { await usb.close().catch(() => {}); throw e; }
  },
  usbInfo: () => backend.present(),
  hasAdb: (unit) => !!findAdbInterface(unit.usb),
  onUnplug: (fn) => navigator.usb?.addEventListener("disconnect", (e) => fn(e.device)),
  async bundleInfo() {
    const j = await json("bundle/bundle.json");
    if (j.schema !== 1) throw new Error("The files on this site need a newer version of this page.");
    return j;
  },
  /** All files, each requested under its own checksum so that no cache can mix two releases. */
  async bundle() {
    const list = await get("bundle/bundle.json"), sums = new Map(JSON.parse(new TextDecoder().decode(list)).files.map((f) => [f.path, f.sha256]));
    return loadBundle(async (path) => path === "bundle.json" ? list : get(`bundle/${path}.bin`, sums.get(path)));
  },
};
