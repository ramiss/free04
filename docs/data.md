# What mods can use

Everything we know a mod can read or do, on the O4 and on the goggles, so that nobody has to find it again. How to exchange messages: [au-communication.md](au-communication.md). Ideas and their chances: [possibilities.md](possibilities.md).

**Keep this up to date**: whoever finds, offers or disproves something changes its line here in the same commit. State of 31 December 2026.

| Mark | Meaning |
| --- | --- |
| **ready** | a mod offers it, use it by name |
| **seen** | read on a real unit, but no mod offers it yet |
| **found** | it is in the firmware; nobody has tried it on a unit |
| **no** | looked for, not there |

## Ready: ask by name

### `au_stats` (AU Stats): the air unit's readings

Not TinkerGlass's own `stats` mod, which measures the goggles. Send to `au_stats`, topic 0: `{"once":1}`, or `{"every":<ms>,"for":<seconds>}` with 200 ms at least and 60 s at most. Several mods may ask at the same time: the fastest request counts, and every answer reaches all who listen. Once a second is enough for a display; ours asks four times a second only with "AU Stats debug" on. The answer is text, `key=value` with commas. A value that cannot be read is left out, so do not count on any of them or on their order.

| Key | Meaning |
| --- | --- |
| `up` | seconds since power-on |
| `cpu`, `f4cpu` | %: the whole unit, all of free04 |
| `mem`, `f4mem` | free/total MB; KB used by free04 |
| `data`, `f4data` | free/total MB of the app storage; KB used by free04 |
| `rec` | free/total MB of the recording storage |
| `reclast`, `recage` | the last known value and its age in seconds, while USB has the storage |
| `chip`, `radio`, `amp`, `flash`, `board` | temperatures in °C from DJI's log, new about every 6 s |
| `motor` | DJI's motor state. 0 on the bench with the motors off; its value when armed has not been seen yet |
| `lowpower` | 1 = low power mode, 0 = full power, with or without recording: the power level DJI's radio manager has set, from its log, at most about 3 s late. Left out while the radio is off (USB power). Seen on both models. Since AU Stats 0.4.0 |
| `gyro` | DJI's number for the kind of gyro chip, from the camera's log. 2 on one Pro .0800, 1 on another, 0 on a standard O4 .0500 |
| `gyro_chip` | the part's name: `ICM-40609-D` for 2, `MPU-6600` for 1, both confirmed on an O4 Air Unit Pro. On the standard O4, 0 is also the `ICM-40609-D` (from the owner; since AU Stats 0.3.1). Left out for any other number. Since AU Stats 0.3.0 |
| `model` | the unit: 5305 = O4 Air Unit Pro, 530 = O4 Air Unit. Since AU Stats 0.3.0, seen on both |

### `au_gyro` (Camera gyro): the camera's orientation, live

On the goggles only listen to `au_gyro` and read with [`au_gyro.h`](../device/sdk/au_gyro.h): 1000 orientations a second in 200 messages, each with its time on the goggles' clock, the delay, the video frame, and how many readings are missing before it. `au_gyro_at()` gives the orientation at one fixed delay, 7 ms. About 14 KB/s, less when there is less room. It runs while a mod listens and the user has **Expose Camera Gyro** on. How: [au-communication.md](au-communication.md#the-cameras-gyro). It runs on both models. On a Pro .0800 the data was 4 to 5.5 ms old in a goggles mod in full power mode, about 8 ms in low power mode ([measured](au-communication.md#measured)).

It is the same data DJI stores in the video: 14,389 of 14,389 messages of a 73 s recording were found there bit for bit, with the same frame numbers and times ([check](hardware-log.md)). So what you do live can be repeated later with the file.

An O4 mod that needs the gyro there can read the same memory itself, without the radio: see [below](#gyro-and-acceleration) and [`au_gyro.c`](../mods/au_gyro/src/au_gyro.c).

### `recname`: the recording

Only listen, topic 0. Comes when a recording starts, every 5 s while it runs, and when it ends: `{"rec":1,"file":"DJI_001/DJI_20261230132419_0001_D.MP4"}`. `rec` is 0 at the end.

### `link`: the connection

Only listen: limit, mode, share, `up`, and `why` there are no messages (off on purpose in Race Mode, or no air unit). See [au-communication.md](au-communication.md#know-what-you-may-send).

### `echo`: a test

Whatever you send to `echo` comes back. Good for measuring your delay.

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
| **gyro: orientation of the camera**, 200 to 500 per second, each with its video frame | the motion chip's log, see [below](#gyro-and-acceleration) | seen |
| **acceleration**, about 40 per second | same log | seen |
| **gyro without the log's delay**, a message every 5 ms with 1 ms steps | the memory the motion chip shares with Linux, see [below](#gyro-and-acceleration); | **ready**: `au_gyro` |
| gyro samples sent to a program of our own | DJI's bus | **no**, only the camera gets them |
| `/dev/dji_imu_data`, which the camera's plug-in names | does not exist on a Pro .0800 | **no** |
| motion sensor as a normal Linux device | no `iio` and no accelerometer class on a Pro .0800 | **no** |
| flight controller over SBUS | seems to end in the radio chip | **no** |

Reading files and logs is free. A new command on DJI's bus is not: try it on the bench only, reading before writing, and with the owner's consent ([safety.md](safety.md)).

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

## Functions for O4 mods

| What | Where |
| --- | --- |
| messages to the goggles | [`f4link.h`](../device/sdk/f4link.h) |
| live data to the goggles: at once, never repeated | `f4link_send_live()`, same file |
| waking up on time | [`f4rt.h`](../device/sdk/f4rt.h) |
| DJI's message bus: join, ask, tell | [`duss.h`](../device/sdk/duss.h). The link mod holds the only free address (0x1204) that the goggles can answer |
| a program with watchdog, memory limit and log | [mods.md](mods.md) |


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

Write an O4 mod that sends its readings under its own name, only when asked, for a limited time, like [`au_stats`](../mods/au_stats/src/au_stats.c). Add it here with the question, the answer and its bytes per second. Then others need only its name.
