## AU Comms (Tinkerglass mod) for mod authors

AU Comms carries two way communication messages between a mod on the goggles and a mod on the O4 Air Unit. It takes care of splitting, repeating, the allowable bandwidth and Race Mode. You open it with your mod's name and send bytes.

```plaintext
goggles mod ── f4link.h ── AU Comms  ))) radio (((  link mod ── f4link.h ── O4 mod
```

Both ends use the same header, [`device/sdk/f4link.h`](../device/sdk/f4link.h). Copy it into your mod; it has no other dependencies.

> On hardware: requests from the goggles to O4 mods and their answers, live data, and the camera's gyro in a separate program on the goggles. Messages between two mods of your own take the same way, but have only been tested with a simulated radio.

## Start

On the goggles, in your TinkerGlass `mod.json`:

```plaintext
"requires": { "ramiss_au_comms": ">=0.15.0 <1.0.0" }
```

On the O4, in your free04 `mod.json`: `"requires": ["link"]`. How to write an O4 mod: [mods.md](mods.md).

## Send and receive

```c
#include "f4link.h"

int fd = f4link_open("my_mod");                    /* your mod's id, the same at both ends; -1: not running yet, try later */
f4link_send(fd, 0, 1, "hello", 5);                 /* topic, your id for it, data, length: up to 32763 bytes */

static f4link_msg m;                               /* 32 KiB: not on the stack */
int r = f4link_recv(fd, &m, 1000);                 /* 1 got one, 0 nothing in 1000 ms, -1 closed: open again */
if (r == 1 && m.op == F4L_MSG)    { /* m.topic, m.data, m.len */ }
if (r == 1 && m.op == F4L_RESULT) { /* m.id is yours; m.data[0]: 1 arrived whole, 0 did not */ }
```

*   **The name is the address.** What "my_mod" sends arrives at "my_mod" on the other end. No numbers to agree on with anybody. Use your mod's id, which TinkerGlass keeps unique (`<owner>_<name>`): up to 24 letters, digits, `.` `_` `-` or spaces.
*   **Topics** 0 to 255 are your own, for different kinds of messages.
*   Use a thread of your own. `f4link_recv` waits.
*   Do not write files in the thread that receives. Writing to the goggles' memory can take 0.3 s, and you miss messages meanwhile. Keep the data in memory and let another thread write it.
*   Up to 64 connections at each end.
*   All mods share one queue, and messages go one after the other. One connection may have 4 messages waiting, together 32 KiB (or a single one of that size); the next is refused. Wait for a `F4L_RESULT` before sending more.
*   `F4L_RESULT` 0 means it was refused or given up. Send it again only if it is still worth it.

## Use what is already there

Before you write a mod for the O4, look into **[data.md](data.md)**: what can be had already, from which mod, and what is known about the rest. You read another mod's data by its name:

```c
static const char ask[] = "{\"every\":1000,\"for\":10}";       /* once a second, for 10 s; ask again before that */
f4link_listen(fd, "au_stats");
f4link_send_to(fd, "au_stats", 0, 2, ask, sizeof ask - 1);
...
if (r == 1 && m.op == F4L_MSG && f4link_is(&m, "au_stats")) { /* "up=812,cpu=31,mem=168/532,chip=46,..." */ }
```

With `f4link_listen`, check with `f4link_is` whose message it is.

The same answer tells your mod which air unit it deals with, so that it can adapt:

| Key | Use it to |
| --- | --- |
| `model` | tell the O4 Air Unit Pro (`5305`) from the O4 Air Unit (`530`) |
| `gyro_chip`, `gyro` | know the motion chip: `ICM-40609-D` or `MPU-6600`, and DJI's number for it |
| `lowpower` | wait for full power (`0`) before you count on low latency or much bandwidth |

Any key can be missing, also for the first half minute after power-on. Ask again then.

## The camera's gyro

The orientation of the O4's camera, 1000 times a second, **about 5 ms old** when your mod has it in full power mode. **In low power mode it is not low latency:** many messages take 15 to 20 ms, and some readings are missing (see [measured](#measured)). For any mod on the goggles. Copy [`au_gyro.h`](../device/sdk/au_gyro.h) beside `f4link.h`:

```c
#include "au_gyro.h"

static int fd = -1; static f4link_msg m; static au_gyro g;      /* keep all three: g counts what is missing */
while (running) if (au_gyro_next(&fd, "my_mod", &m, &g, 100)) {
    /* g.s[0] to g.s[g.n - 1]: orientation q (w, x, y, z) and its time t_us, oldest first */
    /* g.frame, g.frame_us: the camera's video frame and when its picture began */
}
close(fd);                                         /* the O4 stops sending when nobody listens any more */
```

**You listen, you don't ask.** Listening is the on switch, closing is the off switch. AU Comms asks the O4 once for all mods on the goggles, and renews that with 10 bytes every 4 seconds. The data crosses the radio once, however many mods listen. If the goggles vanish, the O4 stops by itself after 10 seconds.

**It runs in the background.** It does not depend on what the screen shows: a menu, a page, a card or nothing. Your mod has to run in the background itself: use a service or a thread, because a page's program ends with the page. `au_gyro_next()` connects again by itself after a restart of AU Comms. Data stops only for these reasons, and [`why`](#know-what-you-may-send) names the first two: the user's choice (Race Mode, 0 %, a switch), no connection, or too little bandwidth.

With **Keep Camera Gyro running** the user can have it sent all the time, so that a mod gets it at once instead of within about a second.

*   Every 5 ms comes a message with 5 orientations, 1 ms apart. That takes about 112 kbps (14000 bytes per second). With less room it sends only the newest of the 5 (60 kbps), then only every fourth message (15 kbps). So look at `g.n` and `g.step_us`, and don't count messages.
*   `au_gyro_rate()` gives the turning speed between two orientations.
*   The user can switch it off (**Expose Camera Gyro**). Then nothing is read and nothing comes.
*   If you pause for more than about 0.1 s, you miss messages. Nobody waits for you, but `g.gap` tells you.
*   **Cam Gyro Diag** in AU Comms's menu shows values and delay as a mod gets them. Its source, [`gyro_test.c`](https://github.com/ramiss/tinkerglass-mod-au-comms/blob/main/gyro_test.c), is a complete example.
*   Prefer to work on the O4 itself? [data.md](data.md#gyro-and-acceleration) says where the data is there.

### Missing readings

Live data is never repeated, so some orientations can be missing: read too late on the O4 (mostly in low power mode), no room, lost on the radio, Race Mode, or your own mod was too slow. Every message tells you:

| Field | Meaning |
| --- | --- |
| `gap` | how many orientations are missing right before `s[0]`. 0: none. -1: this message is older than the last one, it came late |
| `step_us` | the time between two orientations: 1000, with little room 5000 or 20000. Sending fewer on purpose is not a gap |
| `missed` | all missing ones so far, whatever the reason. `live.lost` counts the messages lost on the radio alone |

What to do is your choice:

*   **Turning speed or a smooth picture**: go from the last orientation to `s[0]` in a straight line (slerp), over `(gap + 1) * step_us`. Orientations are absolute, so an error does not add up.
*   **Recording or measuring**: leave the hole and mark it.
*   **A long gap** (say more than 50 ms): start afresh.

If nothing comes at all, no message can tell you: look at how long ago the last one came, and at [`why`](#know-what-you-may-send).

### Its delay, live

Every message says how old it is. All times are microseconds of the goggles' `CLOCK_BOOTTIME`, the clock of the O4 is already converted:

| Field of `g.live` | Meaning |
| --- | --- |
| `t_us` | when the newest value was measured. 0 for the first moments, until the clocks are matched |
| `took_us` | from then until AU Comms had it. Your own delay: the time now minus `t_us` |
| `typical_us`, `worst_us` | the average, and the worst of the last 2 to 4 s |
| `clock_us` | how far the two clocks may be apart: `t_us` and the delays are as uncertain. 100 (0.1 ms) when DJI's radio gives the clock, some thousands when we have to ask over the link |
| `seq`, `lost` | the message's number, and how many never came |

**A delay that never changes:** don't use data when it arrives. Always ask for the orientation of the same time ago, 7 ms:

```c
static au_gyro_track k;                                   /* once */
au_gyro_add(&k, &g);                                      /* for every message */
int ahead, r = au_gyro_at(&k, now_us - AU_GYRO_DELAY, q, &ahead);      /* whenever you need it, such as for a picture */
```

It returns 1 for a measured value and 2 for a predicted one, `ahead` µs beyond the newest reading. 0 means nothing came for more than 20 ms: use your own fallback.

Why it predicts: a message takes 4 to 6 ms and brings the next 5 ms at once, so just before it comes, the newest reading is about 10 ms old. At 7 ms the last few are missing. The prediction lets the camera go on turning as in the last 4 ms. Checked on a hand-held recording (up to 250 degrees per second):

| Ahead | Wrong by, typically | Turning fast, 99 of 100 |
| --- | --- | --- |
| 4 ms | 0.01° | 0.10° |
| 6 ms | 0.02° | 0.20° |
| 10 ms | 0.05° | 0.41° |

Not checked with motors running or at flips. Want measured values only? Then about 17 ms is needed for 99 of 100 in full power mode: what a message takes (up to 12 ms) and the 5 ms until the next one. For low power mode take 25 ms or more.

### In step with the picture

DJI repeats lost radio packets inside the radio chip. Neither its programs nor ours see that, except as a later arrival. Gyro and picture travel separately, so they are **not** lost together: a reading can be missing while the frame is there, and the other way round.

They still cannot drift apart, as long as you match by time or frame number and not by order of arrival:

*   Every reading has its own time (`t_us`) and the number of its video frame (`frame`). After a loss the next one is right again.
*   DJI aims to show each frame at a fixed time after it was taken. A frame that comes too late is dropped, and the one before stays for 10 ms longer. The delay does not add up.
*   A missing reading is told in `g.gap`. A dropped frame is not: the picture on the screen is then one frame older than you expect.

So: take the orientation for the *time* of the picture you see, with `au_gyro_at()`, and never count messages or frames. The delay of the picture itself is steady but not a constant: DJI changed it by 2 ms within a session. Which frame is on the screen at the moment is not offered yet.

### Measured

O4 Air Unit Pro (.0800) and Goggles 3, on the bench, from the motion chip's time stamp until a separate program on the goggles had the data:

| | Full power mode | Low power mode |
| --- | --- | --- |
| typical delay | **4 to 5.5 ms** | about 8 ms |
| 99 of 100 messages within | **7 to 9 ms** most of the time | 15 to 20 ms most of the time |
| worst seen | 122 ms, once in about 70 s | 75 ms |
| messages per second | 200, none missed | about 185: the O4 reads some too late |
| lost on the radio | none | none |

These delays are uncertain by about 3.5 ms (4.5 ms in low power mode), because the two clocks were still matched by asking over the link. Since version 0.10.0 they come from DJI's radio, which keeps both within about 0.1 ms. A first check with that, in low power mode: 4.9 ms typical, 99 of 100 within 8 to 13 ms (15 s only). Recording did not make a clear difference. Behind several brick walls with the antennas covered, in full power mode: typically 4.5 to 5.6 ms, 99 of 100 within 8 to 14 ms, 20 readings missing. About once a minute everything came 0.13 to 0.43 s late, with nothing lost: DJI's menu on the goggles stood still, and the thread that hands us the messages with it, often just after the goggles were put on or taken off. Since version 0.12.0 our messages have a thread of their own there, and go on meanwhile. Test in the mode you will use.

### Send live data yourself

From the O4 to the goggles, for data where only the newest counts: `f4link_send_live(fd, topic, t_us, data, len)`, up to 900 bytes, after `f4link_need()`. It goes out at once, past all queues, is never repeated, and brings no `F4L_RESULT`. Without room it is dropped. On the goggles it arrives with `m.op == F4L_LIVE`; `f4link_live(&m, &h, &n)` gives the data and the fields above.

## Know what you may send

`f4link_listen(fd, "link")` tells you, at once and after every change:

```plaintext
lim=36000,mode=0,share=3,up=1,why=ok
```

| Field | Meaning |
| --- | --- |
| `lim` | bytes per second this end may send, all mods together. In mode 4: what is left for you |
| `mode` | 0 normal, 1 careful, 2 weak link: only urgent messages go, 3 off: for all, or the user switched your mod off, 4 no room for your mod |
| `share` | the allowable bandwidth: what the user allows, in % of the video's bandwidth |
| `up` | goggles only: 1 while the air unit answers. At 0 every message is refused |
| `why` | why there are no messages, see below |

`f4link_state(&m, &s)` reads all of it into an `f4link_status`. It returns 1 if the message was this one.

| `why` | Meaning | What to tell the user |
| --- | --- | --- |
| `ok` | messages go | |
| `race` | **off on purpose**: Race Mode is on. The air unit may well be connected | To change it: AU Comms, **Enable during Race Mode** |
| `wait` | Race Mode is on and the user just enabled messages; the air unit has not started yet | Usually a second or two. If it stays: turn Race Mode off once |
| `user` | off on purpose: the allowable bandwidth is 0 %, or your mod is switched off in the list | Raise the allowable bandwidth, or switch the mod on |
| `silent` | goggles only: an air unit is connected but sends no messages | Is free04 installed and switched on there? |
| `none` | no connection to the other end | Switch the air unit on |

Don't show "not connected" for `race` and `user`: the user chose that, and can choose otherwise.

*   **The video comes first.** At the default 3 % the O4 can send about 290 kbps in low power mode and 3200 kbps at most. The user sees kbps everywhere; the functions here take bytes per second.
*   **Say what you need**: your O4 mod calls `f4link_need(fd, 9000)`, in bytes per second, before it starts a stream, and with 0 when the stream ends. It is held to that, plus a quarter. Without it you get 500 bytes per second, which is enough for a status now and then.
*   **Goggles to O4 is for requests**, not streams: 64 kbps for all. The goggles can only answer, so a message waits up to 60 ms for the O4's next question.
*   **Urgent**: `f4link_send_urgent()` goes first and also over a weak link. Keep it for small things.
*   **Race Mode**: complete silence unless the user allows it. The goggles then see `up=0,why=race`.

## When there is not enough for all

The user puts the mods in an order on the goggles (AU Comms's page, **Mod Priority**) and can switch each one off. The allowable bandwidth is shared out from the top: a mod whose need still fits gets its place, one that does not fit has to wait, and smaller ones behind it may still fit. The screen shows need and limit side by side, and the goggles name the first mod that waits and the limit it would take.

A mod that waits hears `mode=4`, still receives, and may send nothing. If you can do with less, look at `lim` and call `f4link_need` with a smaller number: you get your place at once if it fits. You need not do anything else; `mode=0` tells you that there is room.

## Good manners

*   Let the goggles ask and the O4 answer. For a stream, ask for a rate and a duration, and renew it: `{"every":250,"for":8}`. If the goggles go away, the stream ends by itself.
*   Put several values into one message; small messages cost the most.
*   Put the O4's time or a counter into data that must match the picture. Newer data replaces older: don't repeat what is out of date.
*   Check everything you receive. Any program the system lets connect can send in your mod's name.

## Try it without hardware

[`test/api.c`](https://github.com/ramiss/tinkerglass-mod-au-comms/blob/main/test/api.c) is a complete example of both ends. [`test/whole.sh`](https://github.com/ramiss/tinkerglass-mod-au-comms/blob/main/test/whole.sh) runs it on Linux with 5 % loss.