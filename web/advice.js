// SPDX-License-Identifier: AGPL-3.0-or-later
// Turns an error into {title, text, tips}. The original wording always stays visible in `text`.
const ua = navigator.userAgent;
export const system = /Android/.test(ua) ? "android" : /Windows/.test(ua) ? "windows" : /CrOS/.test(ua) ? "chromeos" : /Linux/.test(ua) ? "linux" : "other";

const DRIVER = {
  windows: ["Windows: DJI’s command interface (“Bulk Interface”, interface 4) needs the WinUSB driver, set once with Zadig. The steps are under “USB trouble” below. DJI Assistant 2 puts its own driver there."],
  linux: ["Linux: your user needs a udev rule for USB vendor 2ca3. The line is under “USB trouble” below."],
  android: ["Android: answer the system’s USB question with OK, and close other apps that use the unit."],
};
const HOLDERS = system === "android" ? [] : ["Close DJI Assistant 2 and other tabs with this page.", "Stop a running adb server: adb kill-server"];
const blocked = () => [...HOLDERS, ...(DRIVER[system] ?? []), "Then replug the USB cable and connect again."];

export function explain(what, error, { seen = false } = {}) {
  const text = String(error?.message ?? error), name = error?.name;
  if (name === "NotFoundError" && /select|chosen/i.test(text)) return { title: "No unit was chosen", text: "Nothing was changed.",
    tips: ["Is the list empty? Check that the unit has power and that the USB cable carries data.", ...(DRIVER[system] ?? [])] };
  if (/did not come back/.test(text)) return { title: "The unit did not come back with ADB", text,
    tips: seen ? ["The browser saw the unit again but could not use it.", ...blocked()] : ["If the unit still has power, just connect again: root may already be on."] };
  if (/claim|access.?denied|access is denied|unable to open/i.test(text) || name === "SecurityError") return { title: "The browser can’t get hold of the unit", text, tips: blocked() };
  if (/it says "nothing"/.test(text)) return { title: "The unit did not say what it is", text, tips: ["Wait until the unit has fully started, then connect again.", ...HOLDERS] };
  return { title: `${what}: this did not work`, text, tips: [] };
}
