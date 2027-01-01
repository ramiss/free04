# The web page

The page that roots an O4 Air Unit and installs, updates and removes the free04 Core Mod and its mods, all from the browser. Its address is https://www.tinkairunit.org/. Static page, no build step of its own. It needs `lib/` and `bundle/`, which the project build copies in.

## Build and try

```
node tools/build.js     # fills web/lib and web/bundle (--no-native only copies)
node tools/serve.js     # http://localhost:8004
```

`http://localhost:8004/?demo=1` runs the whole page with a simulated unit; no hardware is touched.

## What the one button does

**Install persistent root and Core Mod** (later: **Update**) runs `setup()` in `core/unit.js`, the same code as `free04 setup` on the command line:

1. root ADB, if it is not on yet (after a check with temporary root or the battery it is);
2. compares the release on the unit with the one on the site, and installs when they differ. Mods that are on the unit already stay;
3. starts the mods and watches them for 10 seconds. A single crash stops the setup. In all recorded starts a mod was up within 0.4 s, and one that failed did so at once: its third crash came after 3.5 s. Later faults are the launcher's business: it clears its failure count after 35 s, and a new release that fails twice is replaced by the one before;
4. only then turns boot start on. On firmware where a single start was tested it queues the next power-on only.

If an install fails, boot start stays off. With USB power only (no battery) step 3 is left out, because DJI's camera and radio are off then: the mods first run at the next start from the battery, after root ADB, and the launcher watches them. From the click to boot start on it took 25 s on an O4 Pro (01.00.0800) and 16 s on a standard O4 (01.00.0500).

`npm run test:page` clicks through all this in a real browser with the simulated unit.

## Mods

Core parts (Goggles link, Recording name, AU Stats) come with every install and have no buttons: other mods build on them. The unit refuses to switch them off, too. Other mods, now Camera gyro, have **Install** or **Uninstall**. These only mark a change; **Update mods** carries out all of them in one verified install, watches the mods for 10 seconds, and leaves boot start as it was. A mod you uninstalled does not come back with an update. An optional mod that is not on the unit is treated the same: a standard O4 set up before Core Mod 0.2.6 has no Camera gyro, and gets it with **Install**.

This is the same on both models. A mod that was tested on one model only is left out on the other, and can be added there with **Install**.

## Connecting

Connecting asks for the model and the firmware and turns nothing on. If root is on already (free04 started from the battery), the page reads what is installed. If root is off it can not tell: on USB power only, free04 leaves root off, however often the unit has started from its battery. A window then asks how to go on:

- **Ticked: temporary root.** It is only in the unit's memory until it restarts or loses power, and nothing is installed or written. If free04 is installed, it answers through a small temporary file in its own folder.
- **Unticked: battery.** The same window shows the steps (USB out, antennas and fan on, battery in, USB in again). There is nothing to press: the page notices the plug, waits 45 s and connects. If the browser has forgotten the unit, a button lets the user choose it. An installed free04 has turned root on by then. If root is still off, free04 is not running: not installed, boot start off or paused, or this one start was left out after a battery pull.
- **Cancel** disconnects.

On unsupported firmware the page never offers to turn root on.

## Firmware check

After connecting, the page compares the firmware with `recommended` in `contract/devices.json`: the newest one tested on that model (Pro 01.00.0800, standard O4 01.00.0500). Older units see a recommendation to update first and the steps, on Windows with the way back to DJI's USB driver. Firmware newer than that is refused, and the page says so.

## State of the unit

Beside the steps the page shows model, firmware, root, release, boot start, mods, failed starts, power, and the type of the gyro chip. The gyro type and the live usage come from AU Stats, so they need free04 and battery power.

## The Mods page

`mods.html` shows the Core Mod, its parts and the goggles mods, with pictures from `images/`. It never touches USB. The menu at the top right of both pages leads from one to the other. A new mod gets its entry there by hand.

## Diagnostics

**Download diagnostics** makes one ZIP and works at any time, also after a failed connection. `free04 report` does the same on the command line. It only reads.

| Folder | Holds |
| --- | --- |
| `host/` | what the page did, with full error messages; browser; the USB interfaces it may see |
| `unit/` | model, firmware, properties, memory, storage, processes (from here on root ADB is needed) |
| `free04/`, `files/data/free04/` | state, all logs, releases |
| `files/blackbox/` | the latest part of DJI's own logs: system, camera, kernel, update, health, radio of the last flight, newest crash dumps. Can be left out |
| `missing.txt` | what could not be read or was cut |

Serial numbers of the unit, and everything else in the form of a DJI serial number, are replaced. DJI's logs can still hold other identifiers: share the file privately. Tried on an O4 Pro with 01.00.0800, USB power only, from the command line: 53 files in about 30 s.

## Upload

Copy the **contents of `web/`** by FTP, in binary mode, into the folder of your domain. For tinkairunit.org that is the folder cPanel shows as its *document root* under **Domains** (`public_html/` for the main domain of the account, otherwise a folder of its own):

- `index.html`, `style.css`, `icon.svg`, `app.js`, `usb.js`, `advice.js`, `demo.js`, `analytics.js`, `mods.html`, `mods.js`
- the folders `lib/`, `bundle/` and `images/`, complete
- the hidden file **`.htaccess`** (turn on "show hidden files" in your FTP program and in cPanel's File Manager)

For an update, delete `lib/` and `bundle/` on the server and upload them new, so that no old files stay behind.

Then open `https://tinkairunit.org/`. Try `https://tinkairunit.org/?demo=1` first: it runs with a simulated unit and shows whether everything arrived. If "Install" reports that the site did not deliver a file (HTTP 403 or 404), the upload is incomplete or the host's firewall (ModSecurity) blocks that file name; ask your host to allow it for this folder.

The footer shows the web version, for example `1.0.0-1a2b3c4d`: `webVersion` of `package.json` and a checksum of the page's files, written into `app.js` and `mods.js` by the build. If it is not the one the build printed, the browser or the server still has an old copy. The diagnostics hold it too.

## Visitor statistics

Google Analytics is on when `web/analytics.js` holds a Measurement ID. It counts only on the host names listed there, not in the simulation, and not for browsers that send "Global Privacy Control". Because this page can hold root on an air unit, Google's program is not loaded: the page sends the small request itself. No cookies, nothing stored: whoever comes back counts as a new visitor. Google sees the IP address of the visitor, and these events:

| Event | Values |
|---|---|
| `page_view` | address of the page, where the visitor came from, `web_version` |
| `unit_connected` | `unit_model`, `unit_firmware`, `supported` |
| `check_choice` | `choice`: temporary root or battery |
| `setup_finished` | `core_mod`, `boot_start`, `power` |
| `action_failed` | `action`: the name of the step, never the error text |

This needs the `.htaccess` of this version: an older one forbids the request.

## Certificate: required

Browsers allow USB access only over HTTPS (or on `localhost`), so the page can't work on a domain without a certificate. Most web hosts offer a free one. Then open the page with `https://`.
Until then, use `npm run web` and `http://localhost:8004`.

## Password: recommended

The page changes hardware and is experimental, so protect your own copy with a password. With cPanel: **Directory Privacy**, pick the folder, turn protection on, and add a user. cPanel writes this into the folder's `.htaccess`. **Uploading `.htaccess` again removes it**: upload that file once, set the password afterwards, and leave the file out of later uploads.
