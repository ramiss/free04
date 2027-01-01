// SPDX-License-Identifier: AGPL-3.0-or-later
// The mods page is plain HTML. This only fills in the version and counts the visit.
import { MEASUREMENT_ID, startAnalytics } from "./analytics.js";

const WEB = "1.0.0-3d1eee27";      // written by tools/build.js

document.getElementById("web-version").textContent = WEB;
document.getElementById("counted").hidden = !MEASUREMENT_ID;
startAnalytics(WEB);
