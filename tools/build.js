// SPDX-License-Identifier: AGPL-3.0-or-later
// Builds device programs with the Android NDK into out/bundle/, and copies what the web page needs into
// web/lib/ and web/bundle/, so that web/ alone can be uploaded. --no-native reuses built programs.
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { cpSync, existsSync, mkdirSync, readFileSync, readdirSync, rmSync, writeFileSync } from "node:fs";
import { homedir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { stamp } from "./webversion.js";

const root = join(dirname(fileURLToPath(import.meta.url)), ".."), r = (...p) => join(root, ...p), out = r("out", "bundle");
const json = (p) => JSON.parse(readFileSync(p, "utf8")), pkg = json(r("package.json")), devices = json(r("contract", "devices.json"));

export function findClang() {
  const host = { win32: "windows-x86_64", darwin: "darwin-x86_64", linux: "linux-x86_64" }[process.platform];
  const sdks = [process.env.ANDROID_HOME, process.env.ANDROID_SDK_ROOT, process.env.LOCALAPPDATA && join(process.env.LOCALAPPDATA, "Android", "Sdk"), join(homedir(), "Android", "Sdk"), join(homedir(), "Library", "Android", "sdk")];
  const ndks = [process.env.ANDROID_NDK_HOME, ...sdks.filter(Boolean).flatMap((s) => existsSync(join(s, "ndk")) ? readdirSync(join(s, "ndk")).sort((a, b) => parseInt(b) - parseInt(a)).map((v) => join(s, "ndk", v)) : [])];
  for (const n of ndks.filter(Boolean)) { const c = join(n, "toolchains", "llvm", "prebuilt", host, "bin", process.platform === "win32" ? "clang.exe" : "clang"); if (existsSync(c)) return c; }
  throw new Error("Android NDK not found: install it with Android Studio's SDK Manager, or set ANDROID_NDK_HOME");
}
const cc = (o, src, extra = []) => {
  mkdirSync(dirname(o), { recursive: true });
  execFileSync(findClang(), ["--target=aarch64-linux-android28", "-O2", "-s", "-fPIE", "-pie", "-fstack-protector-strong", "-D_FORTIFY_SOURCE=2", "-D_GNU_SOURCE", "-Wall", "-Wextra", "-Werror", "-Wl,-z,relro,-z,now", `-I${r("device", "sdk")}`, "-o", o, ...src, ...extra], { stdio: "inherit" });
};
const walk = (d, p = "") => readdirSync(join(d, p), { withFileTypes: true }).flatMap((e) => e.isDirectory() ? walk(d, p + e.name + "/") : [p + e.name]);

const native = !process.argv.includes("--no-native");
if (native) { rmSync(out, { recursive: true, force: true }); cc(join(out, "f4d"), [r("device", "f4d", "f4d.c")]); cc(join(out, "f4kick"), [r("device", "f4d", "f4kick.c")], ["-ldl"]); }
cpSync(r("device", "sys"), join(out, "sys"), { recursive: true });
writeFileSync(join(out, "sys", "known"), Object.values(devices.models).flatMap((m) => Object.entries(m.firmware).map(([ext, f]) => `${m.product} ${ext} ${f.build}\n`)).join(""));

const mods = [];
for (const id of readdirSync(r("mods")).sort()) {
  if (!existsSync(r("mods", id, "mod.json"))) continue;
  const m = json(r("mods", id, "mod.json"));
  if (m.id !== id || !/^[a-z0-9][a-z0-9_-]{0,31}$/.test(id)) throw new Error(`mods/${id}: id and folder must match`);
  if (native) cc(join(out, "mods", id, "bin", m.program.name), m.program.src.map((s) => s.startsWith("sdk/") ? r("device", s) : r("mods", id, s)), m.program.flags ?? []);
  mkdirSync(join(out, "mods", id), { recursive: true });
  writeFileSync(join(out, "mods", id, "mod.conf"), `bin=${m.program.name}\nargs=${(m.program.args ?? []).join(" ")}\nmem_mb=${m.memory_mb ?? 16}\n${m.core ? "core=1\n" : ""}`);
  mods.push({ id, name: m.name, version: m.version, summary: m.summary, maturity: m.maturity ?? "alpha", core: !!m.core, default: !!(m.core || m.default), requires: m.requires ?? [], models: m.models ?? null });
  for (const x of m.models ?? []) if (!devices.models[x]) throw new Error(`mods/${id}: unknown model ${x}`);
}
rmSync(join(out, "bundle.json"), { force: true });
const files = walk(out).sort().map((path) => { const b = readFileSync(join(out, path)); return { path, size: b.length, sha256: createHash("sha256").update(b).digest("hex") }; });
writeFileSync(join(out, "bundle.json"), JSON.stringify({ schema: 1, release: pkg.version, mods, files }, null, 1) + "\n");

for (const d of ["bundle", "lib"]) rmSync(r("web", d), { recursive: true, force: true });
// every file as .bin: web servers like to block or run names such as mod.conf and ctl.sh
for (const f of files) { mkdirSync(dirname(r("web", "bundle", f.path)), { recursive: true }); cpSync(join(out, f.path), r("web", "bundle", f.path + ".bin")); }
cpSync(join(out, "bundle.json"), r("web", "bundle", "bundle.json"));
cpSync(r("core"), r("web", "lib"), { recursive: true });
cpSync(r("contract", "devices.json"), r("web", "lib", "devices.json"));
console.log(`free04 ${pkg.version}: ${files.length} files, ${(files.reduce((n, f) => n + f.size, 0) / 1024).toFixed(0)} KiB, mods: ${mods.map((m) => m.id).join(", ") || "none"}`);
console.log(`web page ${stamp(root)}`);
