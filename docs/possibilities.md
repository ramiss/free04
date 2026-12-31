# What mods can reach on the O4 Air Unit Pro

From the saved firmware .0800 and read-only looks at a running Pro, 30 Dec 2026. On the standard O4 only what free04
offers was checked ([data.md](data.md)). DJI's files stay untouched in everything below unless it says otherwise.

- **Proven**: done, or read on the running unit.
- **Likely**: the parts are there and running, and the security policy seems to allow it. Not tried.
- **Unknown**: something essential is missing or not understood.

## Ideas looked at, and the outcome

Desk study, 30 Dec 2026; most of it has not been tried on a unit. **Works** means it runs. Reasons and sources: [feasibility.md](feasibility.md).

| Idea | Outcome | Open, or next |
|---|---|---|
| Read the temperature | **Works**: `au_stats`, five sensors from DJI's log, about every 6 seconds | none |
| Low power mode by itself when too warm and not armed | **Likely.** The motor state and the power mode are read already (`au_stats`: `motor`, `lowpower`) | the command that switches low power; what the motor state says when armed |
| Mods talk to the flight controller | Taking over SBUS: **very probably not**, it seems to end in the radio chip. A USB cable to the flight controller: **promising**, driver present, no new Betaflight driver | USB host test; whether Betaflight still arms |
| USB microphone, sound to the goggles | **Promising.** 8 KB/s is enough. Recording as `.m4a`; live sound over Bluetooth trails the picture | USB host test; a Bluetooth mod |
| Gyro to the goggles, later the PC | **Works**: `au_gyro`, 14 KB/s, 1000 orientations a second with their time and the video frame, about 5 ms old in full power mode ([guide](au-communication.md#the-cameras-gyro)) | a delayed picture on the receiving side |
| Head tracking: change the axis values | **Yes on the goggles** by TinkerGlass's sources; our own path about 20 to 40 ms (estimate) | the way out of the O4: USB host test. DJI's own path was not found |
| Swap the cameras of O4 and O4 Pro | **Very unlikely.** Each kernel has the driver of its own sensor only | none |
| Off-the-shelf cameras | Analog and bare sensors: **no**. USB camera: at most a small second picture | USB host test |
| Retransmission off | **No**, it is inside the radio chip. What it means for matching data to the picture: [guide](au-communication.md#in-step-with-the-picture) | none |
| Race Mode in 16:9 | **Unknown**, and it would not save bandwidth: a third more pixels than 4:3 | try it in the menu |

One test decides three of them: whether the O4's USB-C port can work as a host.

## The machine

| | |
|---|---|
| CPU | 4 Arm Cortex-A55 cores at 1.2 GHz, Linux 5.4 |
| Memory | 533 MB, about 180 MB available with the camera idle in standby. The standard O4: 367 MB, about 80 MB available |
| Storage for mods | 57 MB `/data`, 55 MB free |
| Main chip | DJI "E3T": system, camera, video and neural network in one |
| Neural network | 2 DSP cores of the E3T; `dji_nn_server` runs all the time with one scene model, 256×256 input |
| Video hardware | encoders for H.264, H.265 and JPEG, a decoder, lens correction, scaling, noise reduction |
| GPU | none found |
| Camera sensor | OV48C40, 48 megapixels |
| Radio | the second chip, "Sparrow2", with its own firmware, reached over USB inside the unit |

Our programs run as root in DJI's own `dji_services` security context.

## Data

| Data | How | State |
|---|---|---|
| CPU, memory, storage, temperature | system files | proven, on the goggles' card (temperature from DJI's log) |
| Model, type of the gyro chip, low power mode | DJI's logs and properties, by `au_stats` | proven |
| Recording started/stopped, file name, size | recording folder | proven |
| What the radio can carry now, about once a second | DJI's shared link file, read only | proven readable; the values seen in DJI's log |
| Link up, delay and loss to the goggles | our own messages | proven |
| Connected goggles, link mode | same shared link file | proven readable |
| DJI's system, camera and kernel logs | `/blackbox` | proven |
| Recorded videos while the unit is not on USB | recording storage | likely |
| Camera settings and state | DJI's bus, camera commands | likely |
| Flight controller OSD and arming state | DJI's bus (`set_flight_osd_info`, `set_flight_state_info` exist) | likely |
| Neural network results of DJI's scene model | camera process | unknown |
| Gyro | the camera process uses it at up to 32 kHz for stabilisation; the motion chip logs the result live, see [data.md](data.md#gyro-and-acceleration) | shared memory, 0.2 ms old when read: `au_gyro` |
| Microphone | sound device present | unknown |
| Serial ports, I2C, GPIO | device files present; what is wired where is not known | unknown: do not probe blindly |

## Video

What the camera process makes at the same time, in every video mode looked at:

| Stream | Size | For |
|---|---|---|
| recording | up to 3840×2160 at 120 or 3840×2880 at 60 | the MP4 |
| liveview | 1920×1080 at the recording's frame rate | encoded, to the goggles |
| **vision** | **640×360 RGB, 30 per second** | DJI's neural network |

### 1. Changing the picture
Not from a mod as things stand: starting the camera program ourselves failed on 30 December 2026
([log](hardware-log.md#the-camera-program-with-a-library-of-ours-does-not-work-this-way)). The idea was: All video work happens inside one process, `dji_camera3`. Without touching files that means
starting DJI's camera program ourselves with our library loaded first, which is how TinkerGlass gets into the
goggles' programs. Then we could draw into live view frames before they are encoded. Costs: every millisecond is
added to the flight picture's delay, and a crash of ours takes the picture away in flight. The 1080p frames are too
big for effects on the CPU at 60 per second; small overlays are fine.

For overlays there is a better place: the goggles. They have the decoded picture, and a fault there does not stop
the O4 from sending.

### 2. Looking at the picture on the side
The best fit. The `vision` stream is already the right size and format for detection, and DJI built side taps:
- *Frame sharing* to other programs exists (`observer`, `onboard_test`), but on this unit it is only configured for
  photo modes, and its sharing library was not found in the firmware. Unknown.
- *Frame dump*: a tap in the video pipeline writes frames to files on a debug command. The camera's debug socket is
  open on the unit, and the policy lets us send to it. Likely; fine for a proof of concept, not for continuous use.
- *Our library in the camera process* copies `vision` frames into shared memory and a separate program does the
  work. Likely, and the real solution: the pipeline does not wait for us.

Computing: the main chip has hardware for this and DJI uses it on this unit. The runtime is a DJI version of the open
source project TVM (`NNF_TVM`, `runtime_eagle_e3t`), and DJI's model file starts as readable TVM graph text. Two ways:
- *Reuse*: see what DJI's scene model already answers. Likely.
- *Our own model on the DSP*: needs the step that turns a network into this chip's format (`ask3_1`); DJI's tool for
  it is not in the firmware. We would have to work the format out. Unknown, but the most valuable thing to find out.
Until then the CPU can run a small detector; a guess is a few to ten pictures a second, competing with the camera.
Measure before promising. Boxes and labels cost under 5 KB/s, which the link carries easily.

### 3. Our own video link
- *A second small stream over our message channel*: likely. In low power mode 50 KB/s hardly touches the main video
  (see the speed test in hardware-log.md), about 0.4 Mbit/s.
- *Our own encoding over DJI's radio, as a mode*: unknown. Encoded video goes to the radio chip over internal USB, and
  `dji_camera3` holds that connection. We would have to replace the camera program for that mode, and a goggles mod
  would have to take over receiving. Months, not weeks.
- *Our own radio protocol* (modulation, timing, power): not without changing the radio chip's firmware. That breaks
  the rule about DJI's files, risks the unit, and touches radio regulations. Not planned.

### 4. Camera settings
Likely, and the cheapest of the four. The camera process answers dozens of setting commands on DJI's bus, among them:
ISO, shutter, exposure mode, EV, white balance, metering region, exposure lock, sharpness, noise reduction, contrast,
colour effect, anti-flicker, codec, resolution and frame rate, subtitles, file naming, custom modes, zoom, time code.
Many were written for other DJI cameras; which ones this unit obeys must be tried one by one, reading the value first.
Its own capability list names H.264/H.265, normal and D-Log M colour, and 32 video formats.

Mods this opens: settings that follow the light or the flight (lock exposure on arming, switch profile from the
radio), start and stop from any button, and a cap on live view bitrate.

## What stays out of reach without touching DJI's files
- anything inside the radio chip
- anything before our start at power-on (boot, the first seconds)
- modes the sensor setup does not contain
- survival of a DJI firmware update without our update mode

## Suggested order
1. Camera settings over the bus: read all, then change one.
2. A single dumped `vision` frame, shown on the PC.
3. Our library in the camera process, reading only, on the bench, with the time per frame measured.
4. A small detector beside it; boxes on the goggles.
