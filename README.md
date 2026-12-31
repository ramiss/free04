## free04

Root access and mods for your own O4 Air Unit (Pro and Standard / lite), over USB, from the browser at: https://www.tinkairunit.org/

> [!WARNING]
> **You can brick your air unit.** There is no known way to recover one that no longer starts. free04 never  
> writes to the boot, system, vendor or radio partitions, and is built so that a failed start leads back to  
> stock, but nobody can promise that for your unit. Your warranty is gone. Only use hardware you own and can  
> afford to lose.

Status: early. Tested on the bench on both models, not in flight. See the [hardware log](docs/hardware-log.md).

## The two halves

| Name | Runs on | What it is |
| --- | --- | --- |
| **free04 Core Mod** | the air unit | root at power-on, the mod launcher, and four parts: Goggles link, Camera gyro, AU Stats, Recording name |
| **AU Comms (Tinkerglass mod)** | DJI Goggles 3 | the other end of the messages, with the live card |

Goggles link, Recording name and AU Stats are core parts: every install brings them. Camera gyro is optional and can be uninstalled. All four run on both models.

## Compatible devices

| Device | Firmware | Root until power-off | Root at every start |
| --- | --- | --- | --- |
| O4 Air Unit (`za530`) | 01.00.0500 | ✅ | ✅ |
|   | 01.00.0400 | ✅ | ✅ |
|   | 01.00.0300 | ✅ | ✅ |
| O4 Air Unit Pro (`za5305`) | 01.00.0800 | ✅ | ✅ |
|   | 01.00.0700 | ✅ | 🟡 one start tested |
|   | 01.00.0400 | ✅ | 🟡 one start tested |
| any other firmware |   | ❌ refused | ❌ refused |

The newest firmware in the list is the recommended one: the mods were tested there. On the older ones, root and boot start were tested with `o4mod`, the predecessor of free04. The list free04 enforces is [contract/devices.json](contract/devices.json).

## What it can do

![AU Comms on the goggles: the live card and the list of mods in order of priority, drawn with made-up values](docs/images/au-comms.png)

**Root and setup**

|   | State |
| --- | --- |
| Everything from a browser: [tinkairunit.org](https://www.tinkairunit.org/) ([how it works](docs/web.md)), or from the [command line](#quick-start) | ✅ |
| Read model and firmware without changing anything, and recommend a firmware | ✅ |
| **One click**: root, **free04 Core Mod**, start at every power-on; later the same button updates it | ✅ |
| Root ADB shell until power-off, at every start, or for one start | ✅ |
| Install, update and uninstall mods | ✅ |
| Uninstall free04 completely | ✅ |
| Diagnostics: one ZIP with state and logs, serial numbers removed | ✅ |
| Keep root across a DJI firmware update | ✅ with `o4mod`, the same method |
| Go back one release | 🧪 |

**On the goggles, with AU Comms**

|   | State |
| --- | --- |
| **Goggles link**: messages both ways between mods on the air unit and on the Goggles 3 | ✅ |
| **AU Stats**: CPU, memory, storage, temperatures, delay and radio, live on a card and for other mods | ✅ |
| **Which air unit it is**: the model and the type of its gyro chip (ICM-40609-D or MPU-6600) | ✅ |
| **Low power mode**: whether the air unit is in it, as DJI's firmware says | ✅ |
| **Recording name**: the file being recorded | ✅ |
| **Camera gyro**: 1000 orientations a second, about 5 ms from the camera's motion chip to the mod in full power mode, with the delay and missing readings told live. **Not low latency in low power mode** ([measured](docs/au-communication.md#measured)) | ✅ |
| **Allowable bandwidth** and **Mod Priority**: you decide how much of the video's bandwidth mods may use, and which goes first | ✅ |
| **Race Mode**: silence unless you allow messages | ✅ |
| **And much more to come!** |   |

✅ has run on real hardware, on the bench · 🧪 passes the automated tests, with a simulated unit only

free04 does not touch radio power, channels, region or activation.

## How it stays safe

*   **Only** `/data/free04` is written, plus one saved command in the test hook that DJI's own start script reads.
*   **A failed start is followed by a stock one.** Quick battery plugs, for example to silence a beeper, do not count as failed.
*   **Two failed starts** pause free04 until you reset it. Unknown or changed firmware: nothing is started.
*   **A new release starts its mods last**, one that has proven itself starts them early. Each mod is its own process with little memory and priority. Three crashes switch a mod off. If DJI's camera service keeps restarting or memory gets low, all mods stop.
*   **A new release that fails twice** is replaced by the one before it.
*   **Uploads are verified** file by file on the unit before anything is switched over, and boot start is off after every install.

Details, and what this can't protect against: [docs/safety.md](docs/safety.md).

## Two-Way Messaging Built in and Supported By the AU Comms (Tinkerglass mod).

Mods on the Goggles tie in to the AU Comms exposed messages, which also provides stats and fast raw camera gyro data ([guide for mod authors](docs/au-communication.md), [all data on offer](docs/data.md)).

| Ask | You get |
| --- | --- |
| `au_stats` | model, gyro chip type, low power mode, CPU, memory, storage, temperatures, motor state |
| `au_gyro` | the camera's orientation, live, with time, delay and video frame |
| `recname` | recording started, running or ended, and the file name |
| `link` | what you may send now, and why if nothing |

### The video comes first

Data from the air unit takes bandwidth from the video, about one for one. So all mods together get a share that **you** set on the goggles, 3 % at first. That is also the most the picture can lose.

| Allowable bandwidth | Data in low power mode (9.6 Mbit/s) | Data at full power (125 Mbit/s) | For |
| --- | --- | --- | --- |
| 0 % | none | none | messages off |
| 1-3 % | 100-290 kbps | 1200-3200 kbps | best picture |
| 5-10 % | 480-960 kbps | 3200 kbps | calm flying |
| 25 % | 2400 kbps | 3200 kbps | the bench |

A mod that needs more says so on the goggles, and keeps to the allowable bandwidth until you raise it. Over a weak link only urgent messages go. 3200 kbps is the most we have tested. For comparison: the camera's gyro takes about 115 kbps, all readings of the live card about 3 to 11.

**Race Mode**: the air unit sends nothing at all, not even the few small packets that remain at 0 %, unless you allow it on the goggles. If it cannot tell whether Race Mode is on, it sends nothing either. ✅ Switched on and off on hardware.

## Quick start

You need the air unit, a USB cable, and Chrome or Edge. USB power is enough for the setup; the mods run when the unit is on its battery, and then it always needs **antennas and a fan**.

```plaintext
node tools/build.js      # needs Node 20+ and the Android NDK
npm run web              # http://localhost:8004
```

Connect, read what it found, and press **Install persistent root and Core Mod**: it turns root on, installs, watches the mods for 10 seconds, and only then turns boot start on. Windows needs a driver for one USB interface once; the page explains it.  
To put the page on your own web space, see [docs/web.md](docs/web.md).

From a terminal instead (`npm install` first, for USB access):

```plaintext
node cli/free04.js info                      # reads only
node cli/free04.js setup                     # all in one, also for updates
node cli/free04.js install                   # or step by step: files only, boot start stays off
node cli/free04.js boot-once                 # try one start
node cli/free04.js boot-on
node cli/free04.js uninstall
```

After a DJI firmware update, let the unit finish, then disconnect battery **and** USB once before you judge it.

## Writing mods

A mod is a folder with a `mod.json` and a C program. [docs/mods.md](docs/mods.md) has the format, the rules and the message API; [mods/recname](mods/recname) is a complete small example. To talk to a mod on the goggles: [docs/au-communication.md](docs/au-communication.md).

## Where things are

| Folder | What |
| --- | --- |
| [device/](device), [core/](core), [cli/](cli), [contract/](contract) | root access, boot start and the mod launcher |
| [mods/](mods) | the parts of the free04 Core Mod, and other mods that run on the air unit |
| [tinkerglass-mod-au-comms](https://github.com/ramiss/tinkerglass-mod-au-comms) | the goggles' side, in a repository of its own: AU Comms |
| [web/](web) | the web page [tinkairunit.org](https://www.tinkairunit.org/) ([how it works](docs/web.md)) |
| [docs/](docs) | [architecture](docs/architecture.md), [safety](docs/safety.md), [writing mods](docs/mods.md), [messages between O4 and goggles mods](docs/au-communication.md), [data and functions that mods can use](docs/data.md), [hardware log](docs/hardware-log.md), [what mods can reach](docs/possibilities.md), [ideas checked](docs/feasibility.md) |

## Credits

[openO4](https://github.com/oxyp1e/openO4) by oxyp1e found and published the way in. [TinkerGlass](https://github.com/tinkerglass-org/tinkerglass) is the model for the safety design and the source of the message bus work. See [NOTICE](NOTICE).

AGPL-3.0-or-later. Not affiliated with DJI. For your own hardware, within the law where you are. No warranty of any kind.