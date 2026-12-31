# Hardware log

What was seen on real units, and with which program. Simulated tests do not belong here.

## o4mod (predecessor, same hook and start sequence), December 2026

| Unit | Firmware | Result |
| --- | --- | --- |
| O4 | 01.00.0300 (10.00.14.45) | root ADB; boot start |
| O4 | 01.00.0400 (10.00.17.07) | root ADB; boot start; update mode dry runs |
| O4 | 01.00.0500 (10.00.18.08) | update from 0300 in update mode; three starts; tested faults: hang, no ADB, wrong firmware, pause; cold start with video and recording |
| O4 Pro | 01.00.0400 (10.00.16.04) | root ADB; one start |
| O4 Pro | 01.00.0700 (10.00.17.06) | update in update mode; one start |
| O4 Pro | 01.00.0800 (10.00.17.24) | update in update mode; eight starts; cold start with video and recording |

- 0800 on the Pro: the camera service kept restarting after the update until battery and USB were disconnected.
- Not tested: a real start in charger mode with the fixed script; any downgrade.

## free04

### O4 Pro, 01.00.0800 (10.00.17.24), 2026-12-30, command line on a Raspberry Pi

`o4mod` removed first. Powered by the flight battery, goggles off.

| Test | Result |
| --- | --- |
| identify, root ADB from stock USB, status, log | works |
| install; install over an existing release | works, about 5 s; boot start off afterwards |
| boot-once | root ADB at 31 s, nothing queued; the start after it was stock |
| boot-on | root ADB, next start queued; 5 starts |
| mods at start | `link` (no route) and `recname` ran, declared healthy after 35 s |
| a mod that crashes (real bug in `link`) | off after 3 crashes, off for good at the second time |
| fault: hang | hook empty, stock USB, counted as failed |
| fault: ADB does not come up | stock USB restored after 38 s, counted; `boot-on` then refused until `reset` |
| unplugged, with goggles: video and recording | normal; `recname` logged start and end of the recording under DJI's own file name |
| `link`: join DJI's bus (`join=1`, sends nothing) | works as test/factory, 0x0807. As test/diag (0x1e00) it collided with `dji_mb_ctrl`, which DJI's services call |
| `link`: one question to the goggles (0x1c00, 00/01) from 0x0807, unplugged, video running | **arrived**: the goggles' own log shows it and that they could not answer, having no route to 0x0807. Video unaffected. 0x1204 has a route both ways |
| the same question from 0x1204 (perception_agent) | **answered**: 31 bytes, status 0, "WM150 GL"; roughly 20 ms by the log's times, one sample |
| `stats` read over ADB, USB connected | works: CPU, memory, /data, free04's own use; no temperature. The last recording storage reading survives plugging USB in |

DJI's bus library needs more than 64 open files while it loads, else `dlopen` says that some library is "not found". f4d now allows 256. An ADB shell can list names below `/dev/socket` but not with `ls`, which wants file details; `echo dir/*` works.

Found and fixed on the way: XML identification not served; shell lines run two or three times; a line right after another is refused; `flock` does not work in Android's shell; programs can't run from `/data` in DJI's domains; no socket files.

Not tested that day: update mode, rollback, uninstall, charger mode, standard O4, the web page with a real unit, memory guard. Uninstall was tested later by the owner; no logs were kept.

## Live demo, O4 Pro .0800 and Goggles 3, 30 Dec 2026 16:16-16:20

- `free04_link` (later `au_communication`, now `ramiss_au_comms`) 0.2.0 showed the live card while the O4 recorded; the owner saw no glitch.
- 832 readings in about 3.5 minutes; round trip 9-14 ms, 0% unanswered; O4: 1045 messages sent, 5 resent, 0 failed.
- DJI's own figure for what the radio offers the video (`fb_bw`): 9-10 Mbit/s before and after recording, about
  125 Mbit/s while recording (16:17:21-16:18:00). The goggles decoded 30 frames/s of about 32 KB.
- Kept in a shared 1 KB file: `/tmp/wlm_shm_XXXXXXXXX`, three stream numbers at byte 443, then three u32 in kbit/s.
  Readable by our programs, not by an ADB shell.

## Speed test 1, O4 Pro .0800 in low power mode, not recording, 30 Dec 2026 16:51:36-16:52:46

free04 0.1.0-30583a04, `free04_link` 0.3.0. Radio offer: DJI's `fb_bw`. Picture: the goggles' decoder log, average bytes
per frame at 30 frames/s (averages over 5 s windows that do not line up exactly with the steps).

| O4 to goggles | lost | average round trip meanwhile | radio offers the video | picture data per frame |
|---|---|---|---|---|
| none | 0 | 14 ms | 9.6 Mbit/s | 31.5 KB |
| 10-50 KB/s | 0 | 14-16 ms | 9.1-9.4 | 30.8-31.4 |
| 100 KB/s | 0 | 15 ms | 8.9 | 29.8 |
| 200 KB/s | 0 | 15 ms | 8.1 | 28.3 |
| 400 KB/s | 0.0 | 16 ms, worst 132 ms | 6.6, lowest 5.5 | 23.0 |

- The radio takes our data out of the video's share, about one for one. The picture stayed at 30 frames/s with no gap in
  the decoder log; it only gets fewer bits. Back to normal within about 2 s.
- Delay does not depend on size: 32 bytes 14 ms, 1000 bytes 16 ms. 95 of 100 within 21-34 ms.
- Goggles to O4: 37 KB/s one question at a time (900 byte answers, 24 ms). Not the limit of the radio.
- Small messages: 500 per second carried; asked for 1000, the O4 sent about 910, none lost.

## Speed test 2, O4 Pro .0800 at full power, recording, 30 Dec 2026 17:00:52-17:02:01

Same versions as test 1. Goggles picture: 1920x1080 at 100 frames/s.

| O4 to goggles | lost | average round trip meanwhile | radio offers the video | picture data per frame |
|---|---|---|---|---|
| none | 0 | 10 ms | 125.7 Mbit/s | not in the log yet (recording had just started) |
| 10-100 KB/s | 0 | 9-10 ms | 124.6-125.4 | 81.46 KB |
| 200 KB/s | 0 | 10 ms | 124.1 | 81.46-81.47 |
| 400 KB/s | 0 | 10 ms, worst 13 ms | 122.8, lowest 121.0 | 81.47 |

- 400 KB/s has no measurable effect on the picture. It is the most we tried, not the limit.
- Delay by size: 32 bytes 9.7 ms, 1000 bytes 9.9 ms, 95 of 100 within 12 ms. Worst single one of the test 140 ms.
- Goggles to O4: 51 KB/s one question at a time. Small messages: 1000 per second carried, none lost.
- The only gap in the picture, about 0.6 s, is DJI's own change back to low power mode when the recording ended.
- 8 messages failed and about 110 were sent again: the full queue that was still waiting when the link went away. The same numbers come back at every disconnection (8, 16, 24), so it is not the radio.

Both tests were at close range. What a weak link looks like is not measured yet.

## Race Mode, O4 Pro .0800, 30 Dec 2026 17:48:59-17:51

The goggles send the air unit two values, `delay_level` and `qos_disable`, when the link comes up and when they change. DJI's log on the O4 notes it (`wl_mgr: ds_master: link ext info changed`). Race Mode was switched on and off once, in the goggles' Transmission menu:

| Time (O4) | `delay_level` | `qos_disable` | |
|---|---|---|---|
| 17:48:59.5 | 0 | 1 | link comes up |
| 17:49:00.0 | 1 | 0 | half a second later: normal |
| 17:49:35 | **2** | 0 | Race Mode on |
| 17:50:24 | 1 | 0 | Race Mode off |

The same 0 then 1 was seen at three other connections that day. By DJI's library (`libwlm.so` of 01.00.0800) `delay_level` is the lowest three bits of byte 482 of the shared file that `mods/link/src/video.h` reads. Read live by the link mod on the Pro at 18:05 ("Race Mode: silent"), see below. Not known: the values on a standard O4, and with other goggles.

## Started at power-on, the mods cannot read the radio's state (30 Dec 2026, solved)

Mods started by the installer or by `mods-on` run in SELinux domain `dji_services`; at power-on DJI's hook starts everything in `start_dji_system`. The policy (0400, 0700, 0800 of the Pro and 0500 of the standard unit) gives only the first the right to read `/tmp/wlm_shm_*`, and no transition from the second to the first. So after a power-on the link mod could not tell the mode and stayed silent, as intended. `mods-on` cures it until power-off. The speed tests had run without a power-on in between.

Possible fix: the start script asks `dji_blackbox` over the local bus to run `mods.sh`, the way the host does over USB. The policy allows `start_dji_system` to send to `dji_services` (`unix_dgram_socket sendto`), and `perception_agent` has a route to it.

Built so on 30 Dec 2026 (`device/f4d/f4kick.c`, the end of `boot.sh`), with the old way as fallback. **Works on a Pro .0800** (18:24 unit time, restart over USB): the service took the request, `mods.sh` ran as `dji_services`, and the link mod read the transmission mode 2 seconds later. A cold start with the battery is still to be confirmed. From an ADB shell the bus refuses the same program (-1001).


## Switches, Race Mode and limit in one session, Pro .0800 with Goggles 3 (30 Dec 2026, 21:34 to 21:44 unit time)

Release 0.1.0-c797d71b with AU Comms (Tinkerglass mod) 0.7.0, from the unit's own log:

| What | Result |
| --- | --- |
| start without a computer on USB | mods up at 50 s, transmission mode read at 53 s, goggles answer in the same second |
| `stats` switched off and on in the goggles | arrived, 9 s apart |
| Race Mode for 9 s | silent; messages back at once when it ended |
| limit from 6 % to 0 % and back to 3 % | messages off at 0 %, back when raised |
| 2833 messages sent, 802 received | 0 failed, 5 sent again |
| `recname` in the list | missing: it only joined at the first recording. Fixed in recname 0.1.1 |

## Motion data, Pro .0800 (30 Dec 2026)

Read over ADB from the log the motion chip was writing: valid orientation 200 times a second, 1 g at rest. In a saved log of the same unit the video frame number counted 30 per second while the camera ran. Layout: [data.md](data.md#gyro-and-acceleration). Not tried: the standard O4.

Bench tests with `tools/hw/imutest.c`, 22:10 unit time: the chip gave its gyro type (2) to our own address `0x0807` 10 times out of 10, and accepted a request for samples, but sent none while the camera was idle. Camera program and chip went on normally.

Release 0.1.0-4aafb3ac on the Pro and AU Comms 0.8.0 on the goggles were installed at 22:06; both report healthy.

With battery and goggles, 22:14 to 22:17: link up 2 s after the transmission mode was known, 438 messages sent, none failed, 4 sent again, round trip 30 ms; a new order of the mods arrived; the recording's name was logged. `imutest live` during it: request accepted while the camera filmed at 30 fps, no sample came to us in 10 s, camera and sample rate unchanged, no errors in the camera's log. The logged orientation followed the unit when it was moved by hand.

### The camera program with a library of ours: does not work this way

Bench test on the Pro .0800, 22:24 unit time (`tools/hw/tap`), nothing kept over a restart:

| What | Result |
| --- | --- |
| Camera program stopped with DJI's switch and started by us with the library | ended itself after 5 s, before it opened its connection for gyro samples. Our library had copied nothing |
| Cause | SELinux. DJI's camera runs in the domain `start_dji_camera`, our programs in `dji_services`. Ours may open `/dev/media0`, but its first request is refused (`avc: denied { ioctl } ... ioctlcmd=0x7c00`) |
| DJI's own start afterwards, without our library | came up, then aborted after 104 s, and again after another 104 s: `Create wl channel error -1001`, `cam_disp_eng.c` line 1367. `getprop` says `running` all the while, because init starts it again at once |

**Rule: never stop or restart the camera program on a running unit, not even with `dji.camera_service`.** Its channel to the radio did not come back after a restart in this test. Restart the whole unit instead, and do not fly before that. To judge whether the camera is healthy, look for `Service 'dji_camera3'` in `/blackbox/system/kmsg.log`, not at `getprop`.

### Gyro from shared memory: works on the bench

Pro .0800 after a restart, 22:35 to 22:38 unit time, USB plugged in, camera idle, `tools/hw/mem` (reads only):

| What | Result |
| --- | --- |
| messages in 25 s | 5000, one every 5 ms, all checksums good, none replaced while copying |
| age of the newest sample against the chip's time in its log | 0.19 ms median, 1.17 ms at worst |
| the same samples in the log file | 122 ms median, 273 ms at worst |
| processor | 4.8 % of one core asking all the time, 2.2 % sleeping between messages (11 s, 2200 messages, none missed) |
| camera program | one start, no abort |

With battery and goggles, camera filming, 22:42 to 22:50 unit time, 480 s, same program with its normal priority:

| What | Low power mode, 30 fps | Normal and recording, 100 fps |
| --- | --- | --- |
| messages read per second, of 200 | about 147 | 195 to 200 |
| longest usual gap | 30 ms, now and then 200 ms | 17 ms |
| age of a message when read | 0.3 to 0.7 ms median, 5 ms at worst | the same |

The chip itself never paused, so the gaps were our program waking up late. The frame's start was 24.7 to 38 ms before the newest sample. Camera program: one start, no abort.

## Camera gyro from end to end, Pro .0800 with Goggles 3 (30 Dec 2026, 23:14 to 23:17 unit time)

Release 0.1.0-d2730bec, AU Comms 0.9.0, limit 3 %. Read by the page "Camera gyro", a program of its own on the goggles, in windows of 5 s:

| | Low power, 30 fps, 70 s | Full power, recording, 40 s | Full power, 26 s |
| --- | --- | --- | --- |
| typical delay | 7.0 to 8.4 ms | 5.0 to 5.6 ms | 3.8 to 5.1 ms |
| 99 of 100 within | 15 to 32 ms | 7.5 to 8.7 ms; 17 and 80 ms in two windows | 6.8 to 7.6 ms |
| worst | 75 ms | 122 ms | 23 ms |
| missed on the O4 | 977 of 13387 (7 %) | 0 of 8454 | 0 of 5243 |
| lost on the radio | 0 | 0 | 0 |
| radio offers the video | 9 Mbit/s | 125 Mbit/s | 125 Mbit/s |
| round trip of a question | 16 to 20 ms | 9 to 12 ms | 8 ms |

About 0.3 ms of it is the way from AU Comms to the other program. Why low power mode is slower was not measured: both the radio's round trip and the O4's own reading get slower.

From power-on: DJI's part ready and our script at work at about 12 s, mods started at 50 s, first gyro message at 54 s, 0.1 s after the goggles first answered. The time was spent on USB (18 to 34 s), on queueing the next start (to 42 s) and on starting (to 50 s). Changed afterwards: a proven release starts beside that ([safety.md](safety.md#start)).

Release 0.1.0-8861b7aa, restarted over USB at 23:26: mods running at 14.5 s instead of 50 s, healthy at 49 s, root ADB healthy at 31 s, next start queued at 37 s, camera program without an abort. The first gyro message with goggles, from a cold start, is still to be measured. So early, the shared radio file already says mode 1 before the goggles are connected, then 0, then 1 again: a start with Race Mode on is to be checked too.

Same release, cold start on battery with goggles at 23:29: mods at 13 to 14.9 s, link up at 17.0 s, first gyro message at 21.0 s. The last 4 s were ours: the goggles' request came before the gyro mod had connected, and was repeated only after 4 s. Changed afterwards: the mod connects within 0.1 s, the goggles repeat after 1 s. In full power mode there was one stall of about 0.5 s at 23:31:45, cause unknown. Race Mode on at 23:33:06: silent; off: back at 23:33:31.

## The stream against DJI's own recording, Pro .0800 (30 Dec 2026)

The gyro messages read from memory during a 73 s recording at 100 fps, against the metadata inside that video ([`video.py`](../tools/hw/mem/video.py)): 14,389 of 14,389 messages are there with the very same bits, with the same frame number and the same time on the O4's chip clock (difference 0 µs). Not compared yet: the gyro as it arrives on the goggles against the picture the goggles show and record.

## One clock for both ends (30 Dec 2026)

The goggles' kernel lists the O4's chip clock beside its own once a second in `/proc/driver/timesync`; the difference jittered by about 0.035 ms. AU Comms 0.10.0 and link 0.4.0 use it and check it against question and answer. Passed on the simulated chain. Installed on 31 Dec 2026 at 00:05 unit time together with au_gyro 0.2.0, which numbers the readings so that a mod sees every gap (release 0.1.0-12f7b59e); to be tested with both ends connected.

## Shared clock and a start with Race Mode on, Pro .0800 with Goggles 3 (31 Dec 2026, 08:53 to 09:03 unit time)

Release 0.1.0-12f7b59e, AU Comms 0.10.0.

| What | Result |
| --- | --- |
| shared clock | works: "from the radio"; the old way of asking was 0.43 ms off, and thought itself good to 3.7 ms |
| first gyro message | asked for at 18.3 s after power-on (before: 21.0 s) |
| delay, low power mode, 15 s | 4.9 to 5.1 ms typical, 99 of 100 within 7.8 and 12.8 ms; 80 readings missing in 9 s, all missed on the O4 and all told to the mod |
| start with Race Mode already on | silent from the first moment (14.6 s) |
| Race Mode off after 4 minutes | messages back within 0.1 s |
| reason shown on the goggles | **wrong**: "does not answer" instead of "off in Race Mode". The goggles leave the mode field of the shared file at 0 |
| enabled while Race Mode was on | **no effect**: the O4 is silent and the goggles could only answer, so it never heard of it |

Both are changed in AU Comms 0.11.0 and link 0.5.0; passed on the simulated chain.

## Race Mode texts and range behind walls, Pro .0800 with Goggles 3 (31 Dec 2026, 09:26 to 09:35 unit time)

Release 0.1.0-f8cacb62, AU Comms 0.11.0, full power mode.

| What | Result |
| --- | --- |
| "Off in Race Mode" | right. The goggles read the mode correctly on, off and after a disconnect |
| enabled during Race Mode | works: told once, messages 0.24 s later. But three times within 3 s it went off and on again, because older settings still waited in the goggles' queue. Changed in link 0.5.1 |
| behind several brick walls, antennas covered | radio down from 126 to 9 Mbit/s; gyro typically 4.5 to 5.6 ms, 99 of 100 within 8 to 14 ms; 4 messages (20 readings) lost |
| late, but not lost | 132, 131 and 406 ms, once each. The O4 had read them within 2 ms. **Cause found:** DJI's menu thread on the goggles stood still for 162, 161 and 462 ms at those moments, and the thread that hands us messages with it (133, 132, 425 ms; DJI's system.log). See below |
| gyro against the goggles' picture | not possible: the camera was not moved |

Prediction, worked out from the recording of 30 Dec 22:43: see the table in [au-communication.md](au-communication.md#its-delay-live).

### Goggles off the head

DJI's log has every switch of the worn sensor (`gs_proximity`) and of the screen. Compared with our 5-second measurements, full power mode:

| Screen | Measurements | Typical delay (median) | 99 of 100 within (median) | With a burst over 100 ms |
| --- | --- | --- | --- | --- |
| on | 9 | 5.2 ms | 9.8 ms | 0 |
| off | 8 (2 of them in low power mode) | 4.9 ms | 9.7 ms | 1 |
| switched on or off meanwhile | 12 | 5.2 ms | 10.1 ms | 2 |

So DJI does not slow the stream down when the goggles are off the head; the longest time measured with the screen off was about 25 s. While connected, the message thread stood still 7 times in 6 minutes; 4 of those came within 1.1 s after the screen had switched. What the menu does in the other cases is not known.

DJI's bus library (`libduml_frwk.so`) offers a thread of its own for chosen commands: `duss_event_start_threadpool(client, 1)` and the flag 2 in the command's description. AU Comms 0.12.0 uses it; without it everything works as before.

## Gyro in the background and against the picture, Pro .0800 with Goggles 3 (31 Dec 2026, 10:57 to 11:05 unit time)

Release 0.1.0-01d6b7a2, AU Comms 0.12.0, full power mode, "Keep Camera Gyro running" on from 11:00:23.

| What | Result |
| --- | --- |
| Stream in the background | 54,005 messages read on the O4 in 4.5 minutes, 1 missed. Per 30 s on the goggles: oldest message 7 to 16 ms, longest pause 8 to 18 ms; one window with 43 and 44 ms |
| Meanwhile | pages, menus, about 25 switches of the screen, 66 s in a row with the screen off |
| DJI's message thread | stood still for 111 to 187 ms six times while the gyro came; the stream went on. The thread of its own works |
| Messages delivered twice | about 0.7 %, 0.02 to 0.3 ms apart. DJI's library: if it cannot count a message at once, it also hands it to the usual thread. Version 0.12.1 drops the second copy |
| Gyro on after its page was closed | as built: OK saves 90 s, and saving goes on without the page. It went off by itself at the end. The page says so since 0.12.1 |
| Saved values against the O4's video | all 6,644 values looked up from the common time are in the video, bit for bit |
| Gyro against the goggles' recording | where the camera moves enough, the gyro explains 95 to 99 % of the picture's motion |
| Evenness of the picture's delay | within 1 to 2 ms, apart from two steps of 20 and 12 ms. Both are where the goggles' recording leaves out a picture number (34.3 s and 39.8 s), so probably the recording's time and not the live picture |
| Saving on the goggles | stood still for 261 ms once while writing, so 151 ms of readings are missing in the file. Since 0.12.1 the data is kept in memory first |

Tools: `tools/hw/mem/picture.py` and `saved.py`. A recording cannot tell how long the picture takes to the eye, only whether that time changes.

### How the goggles treat late and lost frames

From DJI's `system.log` of 31 Dec 2026, 09:29 to 09:34, 100 frames a second, partly behind several brick walls:

| What | Seen |
| --- | --- |
| what DJI calls display latency | 22.8 to 23.3 ms, average within 0.2 ms from second to second; 21.1 ms at 09:34, when `time_thr_for_sync` had gone from 23 to 15 ms |
| a frame that comes too late | `check delay failed`, then `Drop frame`; the picture before is shown again and the next frame comes at its own time |
| repeated pictures | 11 of 28,611 (0.04 %) |
| gyro messages lost in the same session | 4 |
| frame numbers | DJI's display knows the air unit's number of every frame it shows (`uav_frm_idx`). Not checked: whether it counts like `frame` in our gyro messages |

Lost radio packets are repeated below everything a program can see; no message about it is in the log.

### Setup on USB power only

O4 Pro, 01.00.0800, 31 Dec 2026, 12:07 to 12:13, on a Raspberry Pi's USB port, no battery.

| What | Result |
| --- | --- |
| Version query | answers |
| Root ADB | works, 3.3 s |
| Status | works; the unit reports charger mode (`bootmode` 1), camera and mods are off |
| Boot start | our start script ran 9.8 s after power-on and queued the next start again |
| Power | no restart of its own in 5 minutes |
| Diagnostics | 144 KB in 4.6 s. Before, they never arrived, on battery either: our USB read was larger than the block due, and a block of whole packets does not end such a read. Fixed in `core/adb.js` |
| Not tried here | the install itself, and the standard O4: see the next sections |

### First install through the web page

A second O4 Pro, 01.00.0800, no free04 before, 31 Dec 2026, 12:41 (PC time), Chrome on Windows, USB power only, core mod 0.2.0.

| What | Result |
| --- | --- |
| Connect | needed WinUSB on interface 4 first |
| Root ADB | 3.7 s |
| Whole setup, from the click | 25 s: installed, boot start on, hook queued |
| Installed again with the same parts | works, 12:48 |
| Diagnostics from the page | complete |
| Checked from a Raspberry Pi, 12:58 | root works; all 16 files match the release; boot start on; after the replug our start script ran at 11 s and queued the next start |
| Open | first start from the battery |

## Second O4 Pro: first starts from the battery

O4 Pro, 01.00.0800, original gyro chip (type 1, MPU-6600), Core Mod 0.2.3-17519766 updated through tinkairunit.org on USB power only, 31 Dec 2026. Two starts from the battery, read from the diagnostics.

| | First start of the new release | Second start |
|---|---|---|
| start script | 9.0 s | 9.0 s |
| mods started | 51 s, after root ADB, as intended for a new release | 17 s, early |
| USB switched | 22 s | 22 s |
| root ADB healthy | 39 s | 42 s |
| next start queued | 47 s | 48 s |
| mods healthy | 90 s | 54 s |

No failed start, no interrupted one. The kernel log names the boot reason (`Cold Boot`) in the form the start script looks for. Battery pulled early: tried later on an O4 Pro by the owner, without trouble reported; no logs or figures were kept.

## Standard O4: installed through the web page

O4 Air Unit (standard / lite), 01.00.0500, Core Mod 0.2.3-d3ea3375 through tinkairunit.org on USB power only, 31 Dec 2026. From the diagnostics.

| What | Result |
|---|---|
| Whole setup, from the click | 16 s: installed, boot start on, hook queued |
| Parts | AU Stats only; that version left out Goggles link and Recording name |
| Open | first start from the battery |

From Core Mod 0.2.4 on, Goggles link and Recording name are core parts there, too. Compared before that, in the saved firmware of the standard O4 (01.00.0400 and 01.00.0500) and the Pro (01.00.0800): the nine functions of `libduml_frwk.so` that the link uses differ in the addresses of their texts only, `libwlm.so` has the same functions, and `dji.json` has the same routes. It runs there: see the next sections.

## Standard O4: first starts from the battery, the kernel kills our programs

The same unit, 01.00.0500, 31 Dec 2026, from the diagnostics. Battery and USB, goggles not linked.

- Core Mod 0.2.3 started from the battery without a failed start: root ADB healthy at 34 s, next start queued at 40 s.
- Core Mod 0.2.4: Goggles link joined DJI's bus and set its route. It did not reach the goggles; none were linked, as far as the log shows.
- The kernel (`lowmemorykiller`) killed AU Stats once after 58 s and Goggles link twice, after 13 and 5 s: "cache 63272kB is below limit 65536kB for oom_score_adj 12", with 37 to 47 MB free. The unit has 376 MB in all (the Pro 532), so its file cache is always near that limit. Our programs had 900, almost all of DJI's have -1000, so it could only take ours.
- `MemAvailable` was 59 MB with all three parts running. The launcher stops all mods below 40 MB.

Core Mod 0.2.5 gives its programs 11 instead of 900. By the kernel's defaults they are then only taken when file cache and free memory are both below 16 MB, still before anything of DJI's. The launcher logs when free memory reaches a new low, and the diagnostics show the kernel's limits. It held: see the next section.

## Standard O4: recording with goggles, and the gyro channel

The same unit, 01.00.0500, Core Mod 0.2.5-736cf4b1, Goggles 3 with AU Comms 0.16.0, 31 Dec 2026, 16:44 to 16:50 unit time. Read from the unit afterwards.

| What | Result |
|---|---|
| Goggles link | up at 16:44:26, until USB came back at 16:49; 702 messages sent, 460 received, 4 sent again |
| Recording | 3 min 12 s; Recording name saw its start and end |
| Killed by the kernel | nothing. Before 0.2.5: Goggles link after 5 to 651 s, five times in all, and the other two parts twice or less |
| Lowest free memory | 46 MB, a few seconds after the recording began. The launcher stops all mods below 40 MB |
| Radio's offer to the video (`fb_bw`) | 9.9 Mbit/s in low power mode, about 125 at full power: as on the Pro |

Camera gyro was not on the unit, so the goggles waited for it. The motion chip's channel was read there with [`iccmem`](../tools/hw/mem/iccmem.c), on battery and USB: it is the Pro's, with the same queue address, layout and message length, and a message about every 5 ms. The second memory window of that tool does not exist here (the kernel refuses it); Camera gyro does not use it. From Core Mod 0.2.6 on, Camera gyro comes with the setup on this model, too.

### Camera gyro on it

Core Mod 0.2.6-e2305c30, AU Comms 0.16.x, 17:12 to 17:16 unit time, read on the O4.

| Mode | Messages of the chip | Missed on the O4 |
|---|---|---|
| Full power, recording (1 min 40 s of it), 116 s | 23,132 | 1 |
| Low power mode, 10 s | 1923 | 287 (15 %) |
| Full power, not recording, 10 s | 2095 | 0 |

- None was damaged, and none that it read was left unsent except 5 in low power mode. The delay at the goggles was not measured.
- Nothing was killed. Lowest free memory 45 MB, when the recording began: 1 MB less than without Camera gyro.
- Radio's offer: 8.9 to 10.1 Mbit/s in low power mode, 120 to 126 at full power, with or without recording; 15 and 19 for the first 3 s of the connection.
- **The power mode itself** is in DJI's system log, not to be guessed from the radio's offer: `power_ctrl: sdr_comm_set: ... agent_type SDR, power_level 1` is low power mode, 0 full power, 5 off (USB). It is written at each change and again every few seconds. All 286 readings of the offer in this unit's log fit; a Pro .0800 writes the same line with 1 in low power mode (65 of 65). The camera's side of it: `sysmode_scene_change`, `active` (low power) or `perf_mode`.
- Core Mod 0.2.7-2f0684cb with AU Comms 0.16.3, same unit and day: the card's bandwidth notice, driven by `lowpower`, followed the Control menu's low power switch (seen by the owner). The same on an O4 Pro, tested by the owner afterwards; no logs were kept.
