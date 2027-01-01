// SPDX-License-Identifier: AGPL-3.0-or-later
// The version of the web page: "webVersion" of package.json and a checksum of the page's own files. The build writes it into
// app.js and mods.js, so each page always tells which script really runs, also when a browser or the server kept an old copy.
import { createHash } from "node:crypto";
import { readFileSync, readdirSync, writeFileSync } from "node:fs";
import { join } from "node:path";
const SCRIPTS = ["app.js", "mods.js"];
const LINE = /^const WEB = ".*";/m;
export function webVersion(root) {
  const h = createHash("sha256"), web = join(root, "web");
  for (const f of readdirSync(web).filter((f) => /\.(html|js|css|svg)$/.test(f)).sort()) h.update(`${f}\n${readFileSync(join(web, f), "utf8").replace(/\r\n/g, "\n").replace(LINE, "")}\n`);
  for (const f of readdirSync(join(web, "images")).sort()) h.update(`${f}\n`).update(readFileSync(join(web, "images", f)));
  return `${JSON.parse(readFileSync(join(root, "package.json"), "utf8")).webVersion}-${h.digest("hex").slice(0, 8)}`;
}
export const stamped = (root) => { const v = new Set(SCRIPTS.map((f) => readFileSync(join(root, "web", f), "utf8").match(LINE)?.[0].slice(13, -2))); return v.size === 1 ? [...v][0] : undefined; };
export function stamp(root) {
  const v = webVersion(root);
  for (const f of SCRIPTS) {
    const p = join(root, "web", f), s = readFileSync(p, "utf8");
    if (!LINE.test(s)) throw new Error(`web/${f}: no line for the version`);
    writeFileSync(p, s.replace(LINE, `const WEB = "${v}";`));
  }
  return v;
}
