// SPDX-License-Identifier: AGPL-3.0-or-later
// Serves web/ on http://localhost:8004 (WebUSB works on localhost without HTTPS).
import { createServer } from "node:http";
import { readFile } from "node:fs/promises";
import { join, normalize, extname, dirname, sep } from "node:path";
import { fileURLToPath } from "node:url";
const web = join(dirname(fileURLToPath(import.meta.url)), "..", "web"), port = +(process.env.PORT ?? 8004);
const types = { ".html": "text/html; charset=utf-8", ".js": "text/javascript", ".css": "text/css", ".json": "application/json", ".svg": "image/svg+xml", ".png": "image/png" };
createServer(async (q, a) => {
  let p = decodeURIComponent(new URL(q.url, "http://x").pathname); if (p.endsWith("/")) p += "index.html";
  const f = normalize(join(web, p));
  try { if (!f.startsWith(web + sep)) throw 0; const b = await readFile(f); a.writeHead(200, { "content-type": types[extname(f)] ?? "application/octet-stream", "cache-control": "no-store" }).end(b); }
  catch { a.writeHead(404).end("not found"); }
}).listen(port, "127.0.0.1", () => console.log(`http://localhost:${port}`));
