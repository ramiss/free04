# Developer reference: what mods can use

Every piece of data and every function a mod can use, on the O4 and on the goggles, and what is known about the rest, so that nobody has to find it again. New here? Read the guides first: [messages between both ends](au-communication.md), [writing an O4 mod](mods.md). Ideas and their chances: [possibilities.md](possibilities.md).

- [Find it quickly](#find-it-quickly)
- [Data by name](#data-by-name): [`au_stats`](#au_stats-au-stats-the-air-units-readings), [`au_gyro`](#au_gyro-camera-gyro-the-cameras-orientation-live), [`recname`](#recname-the-recording), [`link`](#link-the-connection), [`echo`](#echo-a-test)
- [Functions](#functions): [messages](#messages-f4linkh), [gyro](#gyro-au_gyroh), [timing and DJI's bus](#for-o4-mods-only)
- [Limits](#limits)
- [What an O4 mod runs in](#what-an-o4-mod-runs-in)
- [On the O4, not offered yet](#on-the-o4-not-offered-yet), with [gyro and acceleration](#gyro-and-acceleration)
- [On the goggles, from DJI](#on-the-goggles-from-dji) and [from TinkerGlass](#on-the-goggles-tinkerglasss-own)
- [Offer something yourself](#offer-something-yourself)

| State | Meaning |
| --- | --- |
| **ready** | a mod offers it, use it by name |
| **seen** | read on a real unit, but no mod offers it yet |
| **found** | it is in the firmware; nobody has tried it on a unit |
| **no** | looked for, not there |

**Keep this up to date**: whoever finds, offers or disproves something changes its line here in the same commit. State of 31 December 2026.

## Find it quickly

For a mod on the goggles:

| You want | Use | Comes |
| --- | --- | --- |
| which air unit it is | `au_stats`: `model`, `gyro_chip` | when asked |
| low power mode or full power | `au_stats`: `lowpower` | when asked |
| temperature, CPU, memory, storage | `au_stats` | when asked |
| whether the motors run | `au_stats`: `motor`; its value when armed is not known yet | when asked |
| how the camera is turned, and how fast | `au_gyro` | 200 messages a second while you listen |
| which video frame a reading belongs to | `au_gyro`: `frame`, `frame_us` | with every message |
| whether it records, and the file name | `recname` | by itself |
| whether an air unit answers, and why not | `link`: `up`, `why` | by itself |
| Race Mode | `link`: `why=race`, only while messages are off because of it | by itself |
| how much you may send | `link`: `lim`, `mode` | by itself |
| head movement, a card, buttons | [TinkerGlass](#on-the-goggles-tinkerglasss-own) | |

## Data by name

All of these are **ready**, on both models. The pattern is always the same: connect under your own mod's name, listen to the other's, ask if it has to be asked.

This complete program prints the readings once a second:

```c
#include "f4link.h"
#include <time.h>

int main(void) {
    static const char ask[] = "{\"every\":1000,\"for\":10}";   /* once a second, for 10 s */
    static f4link_msg m;                                     /* 32 KiB: not on the stack */
    for (;;) {
        int fd = f4link_open("my_mod"), r = 0;
        if (fd < 0) { sleep(1); continue; }                  /* not running yet */
        f4link_listen(fd, "au_stats");
        time_t asked = 0;
        while (r >= 0) {
            time_t now = time(NULL);
            if (now - asked >= 5 || now < asked) {           /* renew it before the 10 s are over */
                f4link_send_to(fd, "au_stats", 0, 1, ask, sizeof ask - 1);
                asked = now;
            }
            r = f4link_recv(fd, &m, 1000);
            if (r == 1 && m.op == F4L_MSG && f4link_is(&m, "au_stats")) printf("%.*s\n", m.len, (char *)m.data);
        }
        close(fd);                                           /* closed: open again */
    }
}
```

Good to know for all of them:

- **The data is not a C string.** It has `m.len` bytes and no zero at the end.
- **Either end can speak first.** An O4 mod can send to a goggles mod at any time without being asked, as `recname` does, and the other way round. Your mod gets what arrives while it is connected.
- **Nothing is kept for a mod that is not connected.** `F4L_RESULT` 1 means that the other end has the message, not that a mod there read it. If it matters, let the other mod answer.
- **Two mods on the same end can't talk to each other this way.** Messages go over the radio to the other end. So a mod on the O4 can't ask `au_stats`, which runs there too: see [on the O4 itself](#on-the-o4-itself).
- **You may hear more than you asked for.** An answer goes to all who listen, also when another mod or AU Comms's own card asked.
- **Silence has a reason.** `link` names it: see [the guide](au-communication.md#know-what-you-may-send).

### `au_stats` (AU Stats): the air unit's readings

Not TinkerGlass's own `stats` mod, which measures the goggles.

| | |
| --- | --- |
| Ask | topic 0: `{"once":1}`, or `{"every":<ms>,"for":<seconds>}` |
| Limits | 200 ms at least, 60 s at most. Without `for`: 5 s. No space before the colons |
| Answer | topic 0, text, `key=value` with commas, less than 400 bytes |
| Several askers | the fastest request that still runs counts. Up to four different rates at once |
| Bandwidth | about 340 bytes per answer |

Once a second is enough for a display; ours asks four times a second only with "AU Stats debug" on. **A value that cannot be read is left out**, so do not count on any of them or on their order.

| Key | Unit | Meaning |
| --- | --- | --- |
| `up` | s | since power-on |
| `cpu`, `f4cpu` | % | the whole unit, all of free04. The average since the last answer: after a pause, the first one covers the whole pause |
| `mem` | MB, free/total | memory |
| `f4mem` | KB | memory used by free04 |
| `data` | MB, free/total | app storage |
| `f4data` | KB | app storage used by free04, new every 30 s |
| `rec` | MB, free/total | recording storage, internal and card together. Left out while USB has it |
| `reclast`, `recage` | MB, free/total; s | instead of `rec`: the last known value since power-on, and its age |
| `chip`, `radio`, `amp`, `flash`, `board` | °C | temperatures from DJI's log, new about every 6 s |
| `motor` | number | DJI's motor state. 0 on the bench with the motors off; its value when armed has not been seen yet |
| `lowpower` | 0, 1 | 1 = low power mode, 0 = full power, with or without recording: the power level DJI's radio manager has set, from its log, at most about 3 s late. Left out while the radio is off (USB power). Seen on both models. Since AU Stats 0.4.0 |
| `gyro` | number | DJI's number for the kind of gyro chip, from the camera's log. 2 on one Pro .0800, 1 on another, 0 on a standard O4 .0500 |
| `gyro_chip` | name | `ICM-40609-D` for 2, `MPU-6600` for 1, both confirmed on an O4 Air Unit Pro. On the standard O4, 0 is also the `ICM-40609-D` (from the owner; since AU Stats 0.3.1). Left out for any other number. Since AU Stats 0.3.0 |
| `model` | number | 5305 = O4 Air Unit Pro, 530 = O4 Air Unit. Since AU Stats 0.3.0, seen on both |
| `temp` | °C | the hottest of Linux's own sensors. Not there in the one reading we have from a Pro: use `chip` |

Temperatures, `motor` and `lowpower` are left out when DJI's log has said nothing about them for 20 s.

#### On the O4 itself

AU Stats also shows its newest reading there, every 2 s, as the *name* of the only file in `/dev/socket/free04/au_stats/now/` (`$F4_BIN/au_stats/now/`). The `/` in values is a `_` there, and the name ends after 250 characters. The website reads it this way over ADB; no mod has done it yet.

### `au_gyro` (Camera gyro): the camera's orientation, live

| | |
| --- | --- |
| Ask | nothing: only listen, with [`au_gyro.h`](../device/sdk/au_gyro.h). AU Comms asks the O4 |
| Comes | as live data, 200 messages a second with 5 orientations each: 1000 a second |
| Each has | its time on the goggles' clock, the delay, the video frame, and how many readings are missing before it |
| Delay | 4 to 5.5 ms in full power mode, about 8 ms in low power mode, on a Pro .0800 ([measured](au-communication.md#measured)) |
| Bandwidth | about 14 KB/s, less when there is less room |
| Needs | **Expose Camera Gyro** on, which is the default, and the optional Camera gyro part on the O4 |

`au_gyro_at()` gives the orientation at one fixed delay, 7 ms. How to use all this: [the guide](au-communication.md#the-cameras-gyro).

It is the same data DJI stores in the video: 14,389 of 14,389 messages of a 73 s recording were found there bit for bit, with the same frame numbers and times ([check](hardware-log.md)). So what you do live can be repeated later with the file.

An O4 mod that needs the gyro there can read the same memory itself, without the radio: see [below](#gyro-and-acceleration) and [`au_gyro.c`](../mods/au_gyro/src/au_gyro.c).

### `recname`: the recording

| | |
| --- | --- |
| Ask | nothing: only listen |
| Comes | topic 0, when a recording starts, every 5 s while it runs, and when it ends |
| Text | `{"rec":1,"file":"DJI_001/DJI_20261230132419_0001_D.MP4"}`; `rec` is 0 at the end |
| Bandwidth | about 20 bytes a second while recording |

- The end comes about 5 s late: it is noticed when the file stops growing.
- Nothing comes while no recording runs. If you start to listen during one, you hear of it within 5 s.
- The date in the name is the O4's clock, which may be wrong.

### `link`: the connection

Only listen. It comes at once and after every change: `lim=36000,mode=0,share=3,up=1,why=ok`. `f4link_state()` reads it. What the fields and the reasons mean: [the guide](au-communication.md#know-what-you-may-send).

On the O4 there is no `up` (`f4link_state()` gives -1), and `why` is only `ok`, `user`, `race` or `none`. Nobody can send to `link`: that is refused.

### `echo`: a test

For measuring your delay **from the O4**: what an O4 mod sends to `echo` comes back from the goggles, always with topic 0. Listen to `echo` first. The O4 does not send anything back, so from the goggles use a small request to a mod instead, such as `{"once":1}` to `au_stats`.

## Functions

Headers in [`device/sdk`](../device/sdk), to copy into your mod. Times are microseconds of `CLOCK_BOOTTIME`.

### Messages: `f4link.h`

For both ends, no dependencies. [Guide](au-communication.md#send-and-receive).

| Function | Does | Returns |
| --- | --- | --- |
| `f4link_open(name)` | connects under your mod's name | a descriptor; -1: not running yet, try later |
| `f4link_recv(fd, &m, ms)` | waits for one message | 1 got one, 0 nothing, -1 closed: close it and open again |
| `f4link_send(fd, topic, id, data, n)` | to your own mod at the other end | 0 handed over, -1 closed or too long. Whether it arrived comes later as `F4L_RESULT` |
| `f4link_send_to(fd, mod, topic, id, data, n)` | to another mod at the other end | same |
| `f4link_send_urgent(fd, topic, id, data, n)` | goes first, also over a weak link. To your own mod only | same |
| `f4link_listen(fd, mod)` | hear what this mod sends from the other end | 0, -1 |
| `f4link_need(fd, bytes_per_s)` | O4 only: what you are going to send; 0 = the stream ended | 0, -1 |
| `f4link_send_live(fd, topic, t_us, data, n)` | O4 only: at once or never, no `F4L_RESULT`. Call `f4link_need()` first | 0 handed over, -1 |
| `f4link_is(&m, mod)` | is the message from this mod | 1 yes |
| `f4link_state(&m, &s)` | reads a message of `link` into an `f4link_status` | 1 if it was one |
| `f4link_live(&m, &h, &n)` | goggles: a live message's data, its times in `h` | the data; `NULL`: not a live message |

| `m.op` | What came | Look at |
| --- | --- | --- |
| `F4L_MSG` | a message | `m.topic`, `m.data`, `m.len`, `f4link_is()` |
| `F4L_RESULT` | the outcome of one of yours | `m.id` (4 bytes, copy them out with `memcpy`); `m.data[0]`: 1 arrived whole, 0 refused or given up |
| `F4L_LIVE` | live data | `f4link_live()` |

### Gyro: `au_gyro.h`

For the goggles, beside `f4link.h`; link with `-lm`. [Guide](au-communication.md#the-cameras-gyro).

| Function | Does | Returns |
| --- | --- | --- |
| `au_gyro_next(&fd, name, &m, &g, ms)` | all in one: connects, listens, connects again. Start with `fd = -1` | 1 new data in `g`, 0 nothing: call it again |
| `au_gyro_read(&m, &g)` | the same for a loop of your own, after `f4link_listen(fd, "au_gyro")` | 1 if it was gyro data |
| `au_gyro_rate(a, b, dt_us, r)` | turning speed between two orientations, radians per second | |
| `au_gyro_add(&track, &g)` | keeps the last 64 orientations | |
| `au_gyro_at(&track, t_us, q, &ahead)` | the orientation at one moment | 1 measured, 2 predicted, 0 not known |

### For O4 mods only

| Function | Does | Returns |
| --- | --- | --- |
| `f4rt(1)`, `f4rt(0)` in [`f4rt.h`](../device/sdk/f4rt.h) | wakes the calling thread up on time, or back to normal. A thread that then runs 0.2 s without a pause is ended | 0 |
| `duss_open(...)` in [`duss.h`](../device/sdk/duss.h) | joins DJI's message bus, once per program. Needs `-ldl` | 0; -1 and the reason as text |
| `duss_ask(...)` | asks one of DJI's programs and waits | the length of the answer; below 0: error |
| `duss_tell(...)` | sends without wanting an answer | 0 handed over |

The link mod holds the only free address on the bus (0x1204) that the goggles can answer.

Reading files and logs is free. **A new command on DJI's bus is not**: try it on the bench only, reading before writing, and with the owner's consent ([safety.md](safety.md)).

## Limits

| What | Limit |
| --- | --- |
| a mod's name | 1 to 24 letters, digits, `.` `_` `-` or spaces; not `link` or `echo`. `f4link_open()` does not report a bad name, but then nothing works |
| one message | 32763 bytes; live: 900 |
| waiting messages per connection | 4, together 32 KiB |
| connections at each end | 64 |
| mods one connection can listen to | 8; more are ignored without a word |
| an O4 mod that named no need | 500 bytes a second |
| an O4 mod that named one | that, plus a quarter |
| from the goggles | 64 kbps (8000 bytes a second) for all mods together |
| live data | not in mode 2 (weak link) or above, and never from the goggles |
| a goggles mod that reads too slowly | no live data while 16 KB wait unread, about 0.1 s of gyro |

## What an O4 mod runs in

Format and rules: [mods.md](mods.md).

| | |
| --- | --- |
| User | root, in DJI's own `dji_services` SELinux context. Not everything is allowed: socket files and programs in `/data` are not |
| `F4_ROOT` | the folder you may write in, `/data/free04`. It is flash memory: write little |
| `F4_BIN` | the running copies, in RAM: `/dev/socket/free04` |
| `F4_MOD` | your mod's id |
| Priority | nice 10 |
| Memory | `memory_mb` of your `mod.json` |
| Files | 256 open at once, 4 MB each |
| Output | stdout and stderr go to the log, 80 lines a second at most |

Take the folders from the environment, never from this page.

## On the O4, not offered yet

| What | Where | State |
| --- | --- | --- |
| what the radio offers the video, kbit/s | `/tmp/wlm_shm_*`, see [`video.h`](../mods/link/src/video.h) | seen |
| Race Mode on or off | same file, `delay_level`: 1 normal, 2 Race Mode | seen |
| distance, height, speed | DJI's system log, same lines as the motor state (`power_ctrl`) | seen, but always 0 on the bench |
| DJI's logs: system, kernel, camera | `/blackbox` | seen |
| recorded videos | below `/mnt/media_rw/*/DCIM`, not while USB has the storage | seen |
| camera settings: ISO, shutter, white balance, EV, codec, ... | commands on DJI's bus to the camera program | found |
| switching low power mode on and off | DJI's bus; the command's number is not known. Reading it: `lowpower` of `au_stats` | found |
| flight controller's screen data and state | DJI's bus: `set_flight_osd_info`, `set_flight_state_info` | found |
| small picture for detection, 640x360, 30 per second | inside the camera program | found |
| orientation of the camera from a log, 200 to 500 per second, each with its video frame, about 0.25 s late. Without the delay: `au_gyro` | the motion chip's log, see [below](#gyro-and-acceleration) | seen |
| **acceleration**, about 40 per second | same log | seen |
| gyro samples sent to a program of our own | DJI's bus | **no**, only the camera gets them |
| `/dev/dji_imu_data`, which the camera's plug-in names | does not exist on a Pro .0800 | **no** |
| motion sensor as a normal Linux device | no `iio` and no accelerometer class on a Pro .0800 | **no** |
| flight controller over SBUS | seems to end in the radio chip | **no** |

### Gyro and acceleration

The motion sensor hangs on a helper chip, not on Linux. That chip sends its samples to the camera program over DJI's bus (`imu_data_mode=duss`), and writes a log that a mod can read while it grows: `/blackbox/flight<newest>/flyctrl/FLY-<flight>-<part>.DAT`. Read on a Pro .0800 on 30 December 2026; this log has not been read on the standard O4. The shared memory below was read on both.

| Record | Name | Content |
| --- | --- | --- |
| 3006 | `dgs_eis_imu_record_data` | orientation as a quaternion `gb_q_cur_w/x/y/z`, video frame `gb_vsync_cnt` and sample within the frame `gb_vsync_pos` |
| 3005 | `dgs_eis_atti_record_data` | the same as angles in degrees, 50 to 100 per second |
| 3346 | `dgs_m_freq_record` | acceleration in g, `gb_acc_raw_x/y/z`. Its later fields did not decode |
| 3345 | `dgs_h_freq_record` | 1000 per second; turning speed `gb_omega_x/y/z` was in one saved log and missing in a live one |

- Each record: `0x55`, 10 bit length, type (2 bytes at 4), time (4 bytes at 6, 3.84 million per second), data from byte 10 to 2 before the end. The data is XORed with the lowest byte of the time.
- The names and types of the fields stand at the start of every file. Read them there: the layout differs between files.
- A block is written about every 0.2 to 0.27 s, so the data is that much late. Fine for a recording or a delayed picture, too slow for moving the live picture.
- A new part starts at about 31 MB, after some minutes. The frame number stands still while the camera is idle; with the camera running it counts the sensor's frames: 30 per second in low power mode, 100 while recording in our test. The samples stayed at 200 per second there; other logs of the same unit have 500.
- **Without the delay, from shared memory.** The chip puts each message for the camera into a small memory it shares with Linux. A mod may read it through `/dev/mem` (SELinux allows it to `dji_services`); the camera is not touched. Seen on a Pro .0800 on 30 December 2026 with [`iccmem`](../tools/hw/mem/iccmem.c).
  - Where: the kernel log prints it at every start, `channel mcu0-ap0-3.0 ... queue head ...(vir)/fffc3e90(phy)`. Take it from there, not from this page.
  - Queue: `dead` (2 bytes), number of slots (2), write counter (4), read counter (4); each counter has its complement in the upper half. Slots of 24 bytes follow from byte 16: address at 8, length at 16. The address is the chip's own; add `0xa0000000` for ours.
  - There is **one** buffer for all slots: a message must be read before the next one, so within 5 ms. Check its checksum (start value `0x3692`).
  - Message: set `02`, id `f7`, layout as under Samples below. 200 per second, each with 10 samples for the last 5 ms: the first repeats the last one of the message before, then the values come in equal pairs, so 1000 different ones per second.
  - Measured on the bench: newest sample 0.2 ms old when read, 1.2 ms at worst; 7200 messages, none lost, none damaged; 2 % of one processor core. Age means since the chip's own time stamp, not since the movement. With the camera filming, 480 s: the chip keeps its beat (5.000 ms, 99.9 % within 0.015 ms) and every message read was fresh. But a program of normal priority wakes up late: it missed about 25 % in low power mode and few otherwise. So `au_gyro` runs at the lowest real-time priority ([`f4rt.h`](../device/sdk/f4rt.h)).
  - The standard O4 .0500 is the same: same channel, same queue address in its kernel log (`fffc3e90`), 64 slots, one buffer, 250 bytes with 10 samples, one message about every 5 ms ([log](hardware-log.md#standard-o4-recording-with-goggles-and-the-gyro-channel)).
  - Read only, whole 4-byte words, only this channel's memory. Never write there.
- Over DJI's bus. Tried on a Pro .0800 on 30 December 2026 with [`imutest`](../tools/hw/imutest.c), as `test`/`factory` (`0x0807`), which no program on the O4 uses. From `0x1204` no answer comes back.
  - Kind of gyro: ask `0x0400`, set `04`, id `72`, data `01 1b`. Answer `00 1b 02 00 02`: the last byte is the type. 14 to 20 ms. **seen**
  - Samples: ask `0x0400`, set `04`, id `4f`, 9 bytes: flags (4 bytes; bit 0 samples, bit 1 more data per sample), samples per message (1), samples per second (2), video frames per second (2). The chip answers `00`. The samples go to the camera program as set `02`, id `f7`: number of samples (2), sample position (1), frame time (8), target orientation (4 floats), then the samples. Nothing came to us, neither with the camera idle nor while it filmed at 30 fps: the chip sends them to the camera only. **no** for a program of our own
  - Reading the camera program's memory is not allowed to mods by SELinux. Starting the camera program with a library of ours is refused too, and restarting it at all breaks the picture until the unit restarts ([log](hardware-log.md#the-camera-program-with-a-library-of-ours-does-not-work-this-way)). **no**
- Turning speed is the difference between two orientations.
- DJI tells gyro chips apart by a number: `imu_type` is 2 on this Pro and 1 on a second one with the original chip, offered as `gyro` by `au_stats` with the part's name as `gyro_chip`. The name is in none of DJI's files searched; the assignment is ours: 2 = ICM-40609-D, 1 = MPU-6600 (both confirmed by the owner). A standard O4 .0500 says 0, which is the ICM-40609-D too (from the owner).

## On the goggles, from DJI

| What | Where | State |
| --- | --- | --- |
| the O4's chip clock, beside the goggles' own | `/proc/driver/timesync`: once a second a row with source (the O4), local (the goggles) and their difference, in µs. It jitters by about 0.035 ms and stops without a connection | used for `t_us` |
| is an air unit connected | `/dev/wlm_shm_XXXXXXXXX`: byte 200. The same layout as `/tmp/wlm_shm_*` on the O4, but the field for the mode (byte 482) stays 0 here | seen, used for `why` |
| is Race Mode on | function `eventTrackGetRacingMode()` in `libapp_util.so`, only inside DJI's program `dji_glasses`: what the Transmission menu shows. DJI asks for it anew at each connection. For a program of your own: `why` | used for `why`, seen |

## On the goggles: TinkerGlass's own

Not ours, and not carried by AU Comms (Tinkerglass mod). Described in TinkerGlass's `docs/mods.md`:

| What | Where |
| --- | --- |
| head movement, 100 per second | `tg_hub.h`, topic IMU: yaw, pitch, roll |
| the goggles' clock | `tg_clock.h` |
| a card over the picture | `tg_popup.h`, one mod at a time |
| screens and buttons | `tg_ui.h` |
| settings, status on Home, log | `tg.h`, `tg_status.h` |

## Offer something yourself

Write an O4 mod that sends its readings under its own name, only when asked, for a limited time, like [`au_stats`](../mods/au_stats/src/au_stats.c).

1. Take a request with a rate and a duration, and let it run out by itself.
2. Call `f4link_need()` while you send, and with 0 afterwards.
3. Leave out what you can't read, and say so here. Never send a guess.
4. Add it under [Data by name](#data-by-name): what to ask, the answer with its units, when nothing comes, and its bytes per second. Say on which model and firmware it was seen.

Then others need only its name.
