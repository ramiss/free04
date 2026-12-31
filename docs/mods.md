# Mods

```
mods/<id>/mod.json
mods/<id>/src/*.c
```

```json
{
  "id": "recname", "name": "Recording name", "version": "0.1.1", "maturity": "alpha",
  "summary": "One sentence for the user.",
  "core": true,
  "requires": ["link"],
  "program": { "name": "recname", "src": ["src/recname.c"], "args": [], "flags": ["-ldl"] },
  "memory_mb": 16
}
```

`"core": true` marks a part that other mods build on (link, recname, au_stats): every install brings it, the page has no button to remove it, and the unit refuses `mod-off`. The launcher still stops one that keeps crashing. Leave it out for your own mods.

`"models": ["za5305"]` lists the models a mod was tested on; without it, all. `"default": true` puts an optional mod into every new setup. On other models the setup leaves the mod out unless the user picks it.

`src` entries starting with `sdk/` come from `device/sdk/`. `node tools/build.js` builds every mod for the O4 (arm64, Android 9) and adds it to the bundle.

## Rules

- Run in the foreground. Print to stdout: lines go to the log (80 per second at most, two files of 128 KiB per mod).
- Exit code 0 means finished: not started again. Anything else is a crash.
- End within 3 seconds after SIGTERM.
- Write only below `$F4_ROOT` (`/data/free04`), and little: it is flash memory.
- `/proc` and DJI's files are for reading. DJI's processes are not yours to stop.

## Messages to the goggles

[`f4link.h`](../device/sdk/f4link.h) talks to the `link` mod:

```c
int fd = f4link_open("my_mod");                 /* your mod's id, the same on the goggles; -1: link not running yet */
f4link_send(fd, 0, 1, "hello", 5);              /* topic, your id for it, up to 32763 bytes */
static f4link_msg m;
if (f4link_recv(fd, &m, 1000) == 1 && m.op == F4L_MSG) printf("%.*s\n", m.len, (char *)m.data);
```

Every message gets a `F4L_RESULT` with its id: 1 arrived whole, 0 did not. Topics are your own numbers. What other mods already offer: [data.md](data.md).

By hand, from the ADB shell: write a file, then move it to `/data/free04/run/outbox/<mod>,<topic>.<anything>`.

### The video comes first

Our data comes out of the video's share of the radio. So the `link` mod limits what all mods send together, five times a second ([`budget.h`](../mods/link/src/budget.h)):

| Mode | When | What goes |
|---|---|---|
| 0 normal | | the user's share of what the radio offers the video. At 3 %: 36 KB/s in low power mode; 400 KB/s at most |
| 1 careful | slow answers, some losses, or the offer is unknown | half of that, small packets |
| 2 weak link | offer below 3 Mbit/s, many losses, answers slower than 100 ms | 8 KB/s at most, urgent messages only; the rest waits |
| 3 off | the user set 0 %, or Race Mode is on without the user's consent | nothing: every message is refused |

The limit falls at once and rises within 2 seconds. The numbers for a weak link are guesses until there is a test at long range.

- `f4link_send_urgent()` is for small things that matter: it goes first, also over a weak link.
- Call `f4link_listen(fd, "link")` to be told the limit (`lim=36000,mode=0,share=3`) and send less when it falls. A full queue refuses messages.
- Before a stream, call `f4link_need(fd, 9000)` with its bytes per second, and with 0 afterwards. You are held to it; without it you get 500. The user sets the share and the order of the mods on the goggles; whoever does not fit waits (`mode=4`).

How it works: the O4 asks, the goggles answer. Goggles data travels in the answers, so only one direction of DJI's routing has to work ([`f4peer.h`](../device/sdk/f4peer.h)); [`f4proto.h`](../device/sdk/f4proto.h) splits, confirms and repeats. The goggles' end is a TinkerGlass mod, AU Comms (Tinkerglass mod), in [a repository of its own](https://github.com/ramiss/tinkerglass-mod-au-comms). How mods on both ends use it together: [au-communication.md](au-communication.md).
