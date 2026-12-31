// SPDX-License-Identifier: AGPL-3.0-or-later
// Visitor statistics with Google Analytics (GA4), without Google's program: this page can hold root on an air unit, so no
// foreign code may run in it. It sends the same small request that Google's gtag.js would send, with nothing but what is
// passed to track(): never serial numbers, logs, error texts or diagnostics. No cookies, nothing stored.
// The request format is Google's own and not documented; if visits stop showing up one day, look here first.
//
// Put the Measurement ID here (Google Analytics > Admin > Data streams > your web stream), e.g. "G-ABC123XYZ". Empty = off.
export const MEASUREMENT_ID = "G-YXGVN0LTVT";
const HOSTS = ["tinkairunit.org", "www.tinkairunit.org"];      // copies of this page elsewhere, and localhost, count nothing

/** The address of one report. v: {id, client, session, number, page, referrer, version, language, screen, active, engaged} */
export function report(v, event, values = {}) {
  const q = new URLSearchParams({ v: "2", tid: v.id, cid: v.client, sid: v.session, sct: "1", seg: v.engaged ? "1" : "0", _s: v.number, _p: v.client.split(".")[0], npa: "1", ul: v.language, sr: v.screen, dl: v.page, dt: "Tinkairunit", dr: v.referrer, en: event });
  if (v.number === 1) { q.set("_fv", "1"); q.set("_ss", "1"); } else q.set("_et", v.active);
  q.set("ep.web_version", v.version);
  for (const [k, x] of Object.entries(values)) q.set(`ep.${k}`, String(x).slice(0, 100));
  return `https://www.google-analytics.com/g/collect?${q}`;
}

let visit = null, last = 0;
export function startAnalytics(version, { demo = false } = {}) {
  try {
    if (!MEASUREMENT_ID || demo || !HOSTS.includes(location.hostname) || navigator.globalPrivacyControl) return;
    const page = new URL(location.origin + location.pathname), now = Math.floor(Date.now() / 1000);
    for (const [k, v] of new URLSearchParams(location.search)) if (/^utm_[a-z]+$/.test(k)) page.searchParams.set(k, v);
    // a new random number at every visit: nobody is recognised, so somebody who comes back counts as new
    visit = { id: MEASUREMENT_ID, client: `${crypto.getRandomValues(new Uint32Array(1))[0]}.${now}`, session: `${now}`, number: 0, page: page.href, referrer: document.referrer, version, language: navigator.language.toLowerCase(), screen: `${screen.width}x${screen.height}` };
    last = performance.now(); track("page_view");
  } catch { visit = null; /* statistics must never stop the page */ }
}
export function track(event, values) {
  try {
    if (!visit) return;
    const now = performance.now(); Object.assign(visit, { number: visit.number + 1, active: Math.round(now - last), engaged: visit.number > 0 }); last = now;
    fetch(report(visit, event, values), { method: "POST", mode: "no-cors", credentials: "omit", keepalive: true }).catch(() => {});
  } catch { /* the same */ }
}
