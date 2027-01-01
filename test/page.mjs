// SPDX-License-Identifier: AGPL-3.0-or-later
// node test/page.mjs [folder for pictures]    clicks through the web page with its simulated unit, in a real browser (Edge or Chrome,
// own temporary profile, no window). No hardware, nothing leaves this computer. BROWSER=<path> names another one.
import { spawn } from "node:child_process";
import { existsSync, mkdtempSync, mkdirSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
const PORT = 8123, root = join(dirname(fileURLToPath(import.meta.url)), ".."), shots = process.argv[2], sleep = (ms) => new Promise((ok) => setTimeout(ok, ms));
const exe = [process.env.BROWSER, "C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe", "C:/Program Files/Google/Chrome/Application/chrome.exe", "/usr/bin/chromium", "/usr/bin/google-chrome"].find((p) => p && existsSync(p));
if (!exe) { console.log("no browser found: set BROWSER"); process.exit(1); }
const profile = mkdtempSync(join(tmpdir(), "f4page-")), server = spawn(process.execPath, [join(root, "tools", "serve.js")], { env: { ...process.env, PORT }, stdio: "ignore" });
const browser = spawn(exe, ["--headless=new", "--disable-gpu", "--no-first-run", "--remote-debugging-port=0", `--user-data-dir=${profile}`, "about:blank"], { stdio: ["ignore", "ignore", "pipe"] });
const address = await new Promise((ok, no) => { let t = ""; browser.stderr.on("data", (d) => { t += d; const m = t.match(/ws:\/\/\S+/); if (m) ok(m[0]); }); setTimeout(() => no(new Error("the browser did not start")), 20000); });
const ws = new WebSocket(address); await new Promise((ok) => { ws.onopen = ok; });
let n = 0; const wait = new Map(), errors = new Map();
ws.onmessage = (e) => { const m = JSON.parse(e.data); if (m.id) { wait.get(m.id)?.(m); wait.delete(m.id); } else if (m.method === "Runtime.exceptionThrown" || (m.method === "Log.entryAdded" && m.params.entry.level === "error")) errors.get(m.sessionId)?.push(m.params.exceptionDetails?.exception?.description ?? m.params.entry?.text); };
const send = (method, params = {}, sessionId) => new Promise((ok) => { const id = ++n; wait.set(id, ok); ws.send(JSON.stringify({ id, method, params, sessionId })); });

async function open(query) {
  const { result: { targetId } } = await send("Target.createTarget", { url: "about:blank" }), { result: { sessionId } } = await send("Target.attachToTarget", { targetId, flatten: true });
  errors.set(sessionId, []); await send("Runtime.enable", {}, sessionId); await send("Log.enable", {}, sessionId); await send("Page.enable", {}, sessionId); await send("Emulation.setFocusEmulationEnabled", { enabled: true }, sessionId);
  await send("Emulation.setDeviceMetricsOverride", { width: 1200, height: 1500, deviceScaleFactor: 1, mobile: false }, sessionId);
  await send("Page.navigate", { url: `http://localhost:${PORT}/${query}` }, sessionId);
  const js = async (code) => { const r = await send("Runtime.evaluate", { expression: `(()=>{${code}})()`, returnByValue: true }, sessionId); if (r.result.exceptionDetails) throw new Error(r.result.exceptionDetails.exception.description); return r.result.result.value; };
  const until = async (what, code, ms = 20000) => { for (const end = Date.now() + ms; Date.now() < end; await sleep(50)) if (await js(`return !!(${code})`)) return; throw new Error(`waited for: ${what}\n   page: ${await js('return document.querySelector("main").innerText.slice(0, 700)')}`); };
  const p = {
    js, until, errors: errors.get(sessionId), text: (sel) => js(`return document.querySelector(${JSON.stringify(sel)}).innerText`),
    visible: (sel) => js(`const e=document.querySelector(${JSON.stringify(sel)}); return !!e && !e.closest("[hidden]")`),
    click: async (act) => { const s = `[data-act=${act}]`; await until(`button ${act}`, `[...document.querySelectorAll('${s}')].some((b) => !b.disabled && !b.closest("[hidden]"))`); await js(`[...document.querySelectorAll('${s}')].find((b) => !b.disabled && !b.closest("[hidden]")).click()`); },
    idle: () => until("the end of the action", 'document.querySelector("#working").hidden', 30000),
    ack: () => js('const a=[...document.querySelectorAll("[data-ack]")].find((x) => !x.closest("[hidden]")); a.click()'),
    shot: async (name, width, height) => { if (width) await send("Emulation.setDeviceMetricsOverride", { width, height, deviceScaleFactor: 1, mobile: false }, sessionId); if (!shots) return; mkdirSync(shots, { recursive: true }); const r = await send("Page.captureScreenshot", { format: "png" }, sessionId); writeFileSync(join(shots, `${name}.png`), Buffer.from(r.result.data, "base64")); },
    connect: async () => { await until("the page", 'document.querySelector("#release").textContent.includes("0.1.0")'); await p.click("connect"); await until("the popup or the end", 'document.querySelector("#check").open || (document.querySelector("#working").hidden && document.querySelector("#state").innerText.trim())'); if (await js('return document.querySelector("#check").open')) await js('document.querySelector("#check-root").click(); document.querySelector("#check-yes").click()'); await sleep(100); await p.idle(); },
    auto: async () => { await p.ack(); await p.click("auto"); await sleep(100); await p.idle(); },
  };
  return p;
}
const is = (got, want, what) => { if (want instanceof RegExp ? !want.test(got) : got !== want) throw new Error(`${what}: "${got}", expected ${want}`); };
const sim = (c, speed = 8) => open(`?demo=1&speed=${speed}&case=${c}`);
const TESTS = {
  "one click on a new unit": async () => {
    const p = await sim("fresh"); await p.connect(); is(await p.js('return document.querySelector("#auto-button").disabled'), true, "without the tick"); await p.shot("1-root"); await p.auto();
    is(await p.text("#notice"), /is installed.*every power-on/, "result"); is(await p.text("#state"), /Boot start\s+on\b/, "state"); is(await p.text("#auto-title"), /up to date/, "title"); is(await p.js('return document.querySelector("#auto-button").hidden'), true, "button"); await p.shot("2-done"); return p;
  },
  "one click updates": async () => {
    const p = await sim("installed"); await p.connect(); await p.until("the comparison", 'document.querySelector("#auto-title").textContent.startsWith("Update")'); await p.shot("3-update"); await p.auto();
    is(await p.text("#auto-title"), /up to date/, "title"); is(await p.text("#mods"), /Example mod two/, "a mod that is not a default stays"); return p;
  },
  "a part that is not tested on this model stays out": async () => { const p = await sim("fresh"); await p.connect(); is(await p.text("#auto-lost"), /not tested on the O4 Air Unit yet: Example for the Pro/, "note"); await p.auto(); is(await p.js('return [...document.querySelectorAll("#mods li")].find((l) => l.dataset.id === "link").innerText'), /Not installed.*Not tested on the O4 Air Unit yet.*Install/s, "its line"); return p; },
  "firmware with one tested start is queued once": async () => { const p = await sim("oneboot"); await p.connect(); await p.auto(); is(await p.text("#notice"), /next power-on only/, "result"); is(await p.text("#boot-now"), /Next power-on only/, "state"); return p; },
  "a crashing mod leaves boot start off": async () => { const p = await sim("crash"); await p.connect(); await p.auto(); is(await p.text("#problem"), /restarted.*Boot start stays off/s, "problem"); is(await p.text("#boot-now"), /^Off/, "state"); return p; },
  "USB power only": async () => { const p = await sim("charger"); await p.connect(); await p.auto(); is(await p.text("#notice"), /every power-on from the battery/, "result"); is(await p.text("#boot-now"), /^On, and queued/, "state"); is(await p.text("#auto-title"), /up to date/, "title"); is(await p.text("#next"), /nothing is pending.*start the unit from its battery/, "next step"); is(await p.text("#mods-now"), /Root, core and mods are only active when the air unit boots up on battery power/, "mods"); is(await p.js('return document.querySelector("#mods-update").disabled'), true, "nothing to update"); is(await p.text("#pick-diff"), /up to date/, "said so"); is(await p.visible("#auto-button"), false, "button when done"); await p.shot("7-usb-done"); return p; },
  "o4mod in the way": async () => { const p = await sim("o4mod"); await p.connect(); await p.auto(); is(await p.text("#problem"), /o4mod.py uninstall/, "problem"); return p; },
  "unplugged during the install": async () => { const p = await sim("unplug"); await p.connect(); await p.auto(); is(await p.text("#problem-title"), /unplugged/, "problem"); is(await p.visible("[data-act=connect]"), true, "connect"); return p; },
  "paused": async () => { const p = await sim("paused"); await p.connect(); await p.ack(); is(await p.js('return document.querySelector("#auto-button").disabled'), true, "button"); is(await p.text("#auto-lost"), /Paused/, "note"); return p; },
  "unknown firmware is refused": async () => { const p = await sim("unsupported"); await p.connect(); is(await p.text("#unsupported-why"), /not supported/, "reason"); is(await p.visible("#auto-card"), false, "setup"); return p; },
  "unknown firmware with root still on: uninstall works": async () => {
    const p = await sim("newfirmware"); await p.connect(); is(await p.text("#new-firmware"), /can still read the log/, "note"); is(await p.visible("#auto-card"), false, "setup"); await p.shot("4-newfirmware");
    await p.click("uninstall"); await sleep(100); await p.until("the question", 'document.querySelector("#ask").open'); await p.js('document.querySelector("#ask-yes").click()'); await p.until("the result", '!document.querySelector("#notice").hidden || !document.querySelector("#problem").hidden', 30000); is(await p.visible("#problem"), false, "problem"); is(await p.text("#notice"), /is removed/, "result"); return p;
  },
  "goggles by mistake": async () => { const p = await sim("goggles"); await p.connect(); is(await p.text("#unsupported-why"), /not a supported air unit/, "reason"); return p; },
  "single steps": async () => {
    const p = await sim("fresh"); await p.connect(); await p.ack(); await p.click("install"); await sleep(100); await p.idle(); is(await p.text("#boot-now"), /^Off/, "boot start after an install");
    await p.click("boot-once"); await sleep(100); await p.idle(); is(await p.text("#boot-now"), /Next power-on only/, "state"); return p;
  },
  "older firmware: update recommended, with the way back to DJI's driver": async () => {
    const p = await sim("oneboot"); await p.connect(); is(await p.text("#firmware-title"), /01\.00\.0800/, "recommendation"); is(await p.text("#firmware-text"), /has 01\.00\.0700/, "current one"); await p.js('document.querySelector("#firmware-how").open = true'); await p.shot("5-firmware");
    if (process.platform === "win32") { await p.js('document.querySelector("#firmware-how a[href*=driver]").click()'); is(await p.js('return document.querySelector("#usb-help").open'), true, "the driver steps"); } return p;
  },
  "core parts are locked, others are installed and uninstalled": async () => {
    const row = (id, b) => `[...document.querySelectorAll("#mods li")].find((l) => l.dataset.id === "${id}").querySelector${b ? "All" : ""}("button")`, p = await sim("fresh"); await p.connect(); await p.auto();
    is(await p.js(`return ${row("example-one", 1)}.length`), 0, "buttons of a core part"); is(await p.js(`return ${row("example-two")}.textContent`), "Install", "an optional one"); await p.js(`${row("example-two")}.click()`);
    is(await p.text("#pick-diff"), /Installs Example mod two/, "what will happen"); await p.shot("8-mods"); await p.click("mods-update"); await sleep(100); await p.idle(); is(await p.js(`return ${row("example-two")}.textContent`), "Uninstall", "afterwards"); is(await p.text("#boot-now"), /^On, and queued/, "boot start kept");
    await p.js(`${row("example-two")}.click()`); is(await p.text("#pick-diff"), /Uninstalls Example mod two/, "removal"); await p.click("mods-update"); await sleep(100); await p.idle(); is(await p.js(`return ${row("example-two")}.textContent`), "Install", "removed"); is(await p.text("#auto-title"), /up to date/, "no nagging"); return p;
  },
  "web version in the footer, nothing counted here": async () => { const p = await sim("fresh"); await p.until("the version", '/^1\\.\\d+\\.\\d+-[0-9a-f]{8}$/.test(document.querySelector("#web-version").textContent)'); is(await p.js('return document.querySelectorAll("iframe").length'), 0, "frames"); return p; },
  "root off: asks first, cancel turns nothing on": async () => {
    const p = await sim("usbinstalled"); await p.click("connect"); await p.until("the popup", 'document.querySelector("#check").open'); is(await p.js('return document.querySelector("#check-root").checked'), false, "unticked"); is(await p.visible("#check-yes"), false, "no button to press for the battery"); is(await p.text("#battery"), /notices each one[^]*Unplug USB[^]*plug in the battery[^]*Plug USB back in/, "the steps at once"); await p.until("what it waits for", '/Waiting for you to unplug/.test(document.querySelector("#battery-wait").textContent)'); await p.shot("10-ask"); await p.js('document.querySelector("#check-root").click()'); is(await p.visible("#battery"), false, "ticked: no steps"); is(await p.text("#check-yes"), "Continue with temporary root", "button"); await p.js('document.querySelector("#check-root").click()');
    is(await p.text("#history"), /^(?![^]*root is on)/i, "nothing turned on"); await p.js('document.querySelector("#check-no").click()'); await p.idle(); is(await p.text("#notice"), /Nothing was changed/, "notice"); is(await p.visible("[data-on=connect]"), true, "back at the start"); return p;
  },
  "root off: temporary root allowed": async () => { const p = await sim("usbinstalled"); await p.connect(); is(await p.text("#state"), /Root\s+Rooted, permanent\n[^]*update available[^]*Mods\s+2 installed[^]*Gyro\s+Re-connect under battery power/, "state"); is(await p.text("#mods"), /^(?![^]*battery)/, "said once, not for every mod"); is(await p.text("#mods-now"), /Root, core and mods are only active when the air unit boots up on battery power/, "above the list"); is(await p.text("#next"), /^An update is available/, "next step"); await p.shot("13-usb"); is(await p.text("#history"), /Temporary root is on/, "history"); return p; },
  "root off: battery instead, free04 is there": async () => {
    const p = await sim("usbinstalled"); await p.click("connect"); await p.until("the popup", 'document.querySelector("#check").open'); await p.js('document.querySelector("#battery-demo").click()'); await p.until("the unplugging, and a way on if the browser forgot the unit", 'document.querySelector("#battery-1").className === "done" && !document.querySelector("#battery-pick").hidden'); await p.shot("11-battery"); is(await p.visible("#check-choice"), false, "the other way is gone"); 
    await p.until("the countdown", '/Checking in \\d+ s/.test(document.querySelector("#battery-wait").textContent)'); await p.shot("11-battery-back"); await p.until("the state", '/Rooted/.test(document.querySelector("#state").innerText)'); await p.idle(); is(await p.text("#history"), /Root was on already/, "history"); is(await p.text("#history"), /^(?![^]*Temporary root is on)/, "no temporary root"); return p;
  },
  "root off: battery instead, nothing there, then install": async () => {
    const p = await sim("fresh"); await p.click("connect"); await p.until("the popup", 'document.querySelector("#check").open'); await p.js('document.querySelector("#battery-demo").click()'); await p.until("the unplugging, and a way on if the browser forgot the unit", 'document.querySelector("#battery-1").className === "done" && !document.querySelector("#battery-pick").hidden');
    await p.until("the answer", '/Root is still off/.test(document.querySelector("#notice").innerText)'); await p.idle(); is(await p.text("#state"), /Off after the battery start/, "state"); is(await p.text("#summary"), /, root off after/, "summary"); is(await p.visible("#auto-root"), true, "the install says that it turns root on"); await p.shot("12-noroot"); await p.auto(); is(await p.text("#notice"), /is installed/, "installed"); return p;
  },
  "connecting shows what is installed": async () => {
    const p = await sim("charger"); await p.connect(); is(await p.text("#state"), /Rooted, temporary[^]*Not installed[^]*Gyro\s+Install free04 and power with a battery to check/, "new unit"); await p.shot("9-new"); const q = await sim("installed"); await q.connect(); is(await q.text("#state"), /Root\s+Rooted, permanent\n[^]*update available/, "installed"); await q.until("the gyro", '/Gyro\\s+ICM-40609-D/.test(document.querySelector("#state").innerText)'); is(await q.text("#summary"), /, rooted, permanent, /, "summary"); await q.shot("9-installed");
    const r = await sim("unsupported"); await r.connect(); is(await r.text("#state"), /not checked/, "unsupported: root is not turned on"); return q;
  },
  "newest tested firmware: no recommendation": async () => { const p = await sim("fresh"); await p.connect(); is(await p.visible("#firmware-card"), false, "card"); return p; },
  "newer firmware: said, no update offered": async () => { const p = await sim("unsupported"); await p.connect(); is(await p.text("#firmware-title"), /newer/, "title"); is(await p.visible("#firmware-how"), false, "steps"); return p; },
  "diagnostics: after a failed connect, and with root": async () => {
    const catcher = 'window.got=[]; const u=URL.createObjectURL; URL.createObjectURL=(b)=>{window.got.push(b.size); return u.call(URL,b)}; HTMLAnchorElement.prototype.click=function(){window.named=this.download}';
    const a = await sim("claim"); await a.connect(); is(await a.text("#problem-title"), /get hold/, "problem"); await a.js(catcher); await a.click("report"); await sleep(100); await a.idle(); is(await a.text("#notice"), /Without root/, "result");
    const p = await sim("installed"); await p.connect(); await p.js(catcher); await p.click("report"); await sleep(100); await p.idle(); is(await p.text("#notice"), /Diagnostics saved: \d\d files/, "result"); is(await p.js("return window.named"), /tinkairunit-diagnostics.*zip$/, "name"); await p.shot("6-diagnostics"); return p;
  },
  "the mods page: pictures, menu, version, and the way back": async () => {
    const p = await open(""); await p.until("the page", 'document.querySelector("nav a[href=\'mods.html\']")'); is(await p.text("nav [aria-current]"), "Install", "where we are"); await p.js(`document.querySelector("nav a[href='mods.html']").click()`);
    await p.until("the mods page", 'document.title.startsWith("Mods") && /^1\\.\\d+\\.\\d+-[0-9a-f]{8}$/.test(document.querySelector("#web-version").textContent)'); is(await p.text("nav [aria-current]"), "Mods", "where we are"); await p.js('for (const i of document.images) i.loading = "eager"');
    await p.until("all pictures", 'document.images.length === 3 && [...document.images].every((i) => i.complete && i.naturalWidth === +i.getAttribute("width") && i.naturalHeight === +i.getAttribute("height"))'); is(await p.js('return document.documentElement.scrollWidth <= innerWidth'), true, "no sideways scrolling");
    await p.shot("14-mods", 1200, 2700); await p.shot("15-mods-phone", 390, 5200); is(await p.js('return document.documentElement.scrollWidth <= 390'), true, "fits a phone"); await p.js('document.querySelector("nav a").click()'); await p.until("the install page", 'document.querySelector("#release")?.textContent.match(/Core Mod \\d/)'); await p.shot("16-start-phone", 390, 900); return p;
  },
  "the real page loads its files": async () => { const p = await open(""); await p.until("the release", 'document.querySelector("#release").textContent.match(/Core Mod \\d/)'); is(await p.js('return document.querySelector("#no-usb").hidden'), true, "WebUSB"); is(await p.text("#supported"), /O4 Air Unit Pro/, "list"); await p.shot("0-start"); return p; },
};
const expected = /ERR_|SIMULATED|favicon/;
let bad = 0;
await Promise.all(Object.entries(TESTS).map(async ([name, t]) => {
  try { const p = await t(); const e = p.errors.filter((x) => !expected.test(x)); if (e.length) throw new Error(`errors on the page: ${e.join("; ")}`); console.log(`ok   ${name}`); } catch (e) { bad++; console.log(`FAIL ${name}\n   ${e.message}`); }
}));
await send("Browser.close"); await sleep(500); browser.kill(); server.kill();
for (let i = 0; i < 10; i++) try { rmSync(profile, { recursive: true, force: true }); break; } catch { await sleep(300); }
process.exit(bad ? 1 : 0);
