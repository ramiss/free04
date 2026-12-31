# Safety

## What can go wrong

An O4 has no recovery mode we know of. It has two firmware slots, but free04 does not rely on the bootloader switching between them. So the rule is simple: never write anything the unit needs to start.

| Written | When | If it is damaged |
| --- | --- | --- |
| `/data/free04/` | install, settings, logs | free04 does not start; DJI's software does not read it |
| `/dev/socket/free04/` | mods start | RAM: gone at power-off |
| `/cache/upgrade_test/` (2 files) | when a start is queued | DJI's test program finds no valid command and does nothing |

Not protected against: a full or worn-out `/data` or `/cache`, a DJI update that changes how the hook is read, a mod with root rights that does something destructive on purpose, power loss inside DJI's own updates, and heat. An air unit on the bench overheats without a fan. Transmitting without antennas can destroy the radio.

## Start

DJI's `start_upgrade_test.sh` runs one saved command at every start and deletes it. free04's start script then goes through two parts.

**Quiet.** It queues the next start again at once, stops if free04 is off, the firmware is not the one it was installed for, or two starts failed, and waits for DJI's USB to be ready. It touches nothing but its own files and the hook. A battery that is pulled here, for example to silence a beeper, counts for nothing, however often.

**Risk.** It notes that this part begins, and starts nothing if that can't be written. Then it switches root ADB on and wants to see it healthy for 10 seconds; if not, it restores stock USB, takes the next start out of the queue and counts a failed start. After that it starts the mods, with their own failure count. A release that was healthy at its last start gets its mods at the beginning of this part, beside root ADB. A new release, or one whose last start failed or lost power, gets them last.

If the risk part ends early, the next start looks up in the kernel's log why the unit started:

| The unit | Meaning | What happens |
| --- | --- | --- |
| had no power ("Cold Boot") | battery pulled, or a hang that the pilot ended by pulling it | this start stays stock, the next one is normal again. Six in a row without a healthy start pause free04 |
| restarted itself, or the reason can't be read | crash, watchdog | counts as a failed start, this start is stock, and boot start stays off until you turn it on |

So a start that failed or lost power half way is always followed by a stock one. Pulling the battery before the mods ran for 35 s does not count against them either, but after two such starts in a row the next one goes without mods.

With USB power only, the unit starts in charger mode: DJI's camera and radio stay off, and free04 only queues the next start again. This never counts as a failed start.

## Mods

`f4d` runs each mod as a process with nice 10, a memory limit, at most 4 MB per file and no core dumps; when memory runs out it goes before anything of DJI's. The standard O4 has little to spare: 45 MB free was the lowest while recording with all four parts running, and below 40 MB the launcher stops all mods. A mod still runs as root: the limits stop accidents, not malice.

| Event | Result |
| --- | --- |
| 3 crashes within 120 s | mod off until the next start; the second start in a row: off until you turn it on |
| DJI's camera service goes down twice within 60 s | all mods stop; counts as a failed mod start |
| less than 40 MB free for about 6 s | same |
| two failed mod starts | back to the release before, or mods pause |

Root ADB is not affected by any of these.

## DJI firmware updates

Update mode (`update-on`) keeps the hook queued while old firmware runs and touches nothing. On new firmware it waits until no firmware partition was written for 120 s, notes what changed, and turns root ADB on for that start only. Then install again, if the new firmware is supported.

After an update, let the unit finish and then disconnect battery and USB once. On a Pro with 01.00.0800 the camera service kept restarting until that was done.

## The radio link

The link mod gets its route with the release; `off` in `state/link.conf` takes it away, and then nothing is sent. It adds a command that DJI's software does not use, and slows down when nobody answers. All mods together stay below the share of the video's bandwidth that the user sets on the goggles (3 % at first, 1 % until the goggles have said so, 400 KB/s at most), and below less than that when the link gets weak. At 0 % no mod can send; a few small packets per second or less remain, so that the goggles can switch it on again.

Measured on the bench only ([hardware log](hardware-log.md)). Nothing is known about long range: do not fly with it.

In Race Mode the link mod sends nothing, unless the user opted in on the goggles. It checks before every message, and it also stays silent while it cannot tell the mode. The user's consent is kept in `state/race_ok`, because in the silence nobody could tell it. If the user enables messages while Race Mode is already on, the goggles send that one word (5 bytes, once a second until the O4 speaks, ten times at most); it is the only thing they ever send unasked.
