# Architecture

```
browser (web/) ─┐                      USB                       O4
CLI (cli/) ─────┴ core/unit.js ── DUML shell line ──▶ ctl.sh      changes state, writes the hook
                               ── ADB (root) ───────▶ files, answers, logs

power-on ─ DJI's test hook ─▶ boot.sh ─▶ root ADB ─▶ queue next start ─▶ mods.sh ─▶ f4d ─▶ mods
```

- `core/` one host library for browser and Node; `usb` is a WebUSB device in both.
- `contract/devices.json` supported models and firmware, used by host and unit.
- `device/sys/` shell scripts on the unit. `ctl.sh` is the only thing that changes state.
- `device/f4d/` runs and guards the mods. `device/sdk/` headers and code for mods.
- `tools/build.js` builds everything into `out/bundle/` and copies it to `web/`.

**Why two USB paths.** SELinux stays enforcing. The ADB shell may write `/data` but not the hook in `/cache`, nor talk to mods; a shell line over DJI's own USB protocol may write both, but shows no output. So files travel over ADB, and changes run through the shell line and leave their answer in `run/ctl.<nonce>`.

**Shell line rules** (measured on a Pro, 01.00.0800). DJI's handler puts the text into two or three commands, so a line is always wrapped in parentheses: all copies but the first are then syntax errors. It takes one line at a time and answers status 0 when it took it; right after another line it refuses, so the library retries.

**Where mods run.** SELinux lets the start script write programs to `/data` but not run them there. `mods.sh` copies them to `/dev/socket/free04` (RAM), whose label it may run. Mods talk over an abstract socket, because socket files are not allowed either.

**On the unit**

```
/data/free04/{boot,update,mods,ctl,common}.sh
             current previous          names of releases
             v/<release>/              f4d, manifest, sys/, mods/<id>/
             state/                    enabled, bootstart, fails, modfails, mods_on, off/<mod>, link.conf …
             log/  run/
```
