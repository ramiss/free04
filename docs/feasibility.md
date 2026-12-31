# Ideas: what looks possible

Desk study, 30 Dec 2026, from the saved firmware (Pro 01.00.0800, standard 01.00.0500), logs of earlier tests, TinkerGlass's sources and public documents. Tried on a unit since then: temperature, the power mode and the gyro, which free04 now offers ([data.md](data.md)). The rest was not. Our rule stays: DJI's files are not changed. What the unit offers in general: [possibilities.md](possibilities.md).

| Idea | Verdict | First step |
|---|---|---|
| [Temperature, automatic low power](#temperature-and-low-power) | **Reading: works** (`au_stats`). Switching: likely | find the command |
| [Flight controller](#flight-controller) | SBUS: no. **Over USB: promising** | USB host test |
| [USB microphone](#usb-microphone) | **promising** | USB host test |
| [Gyro to the goggles](#gyro) | **works**, about 5 ms from chip to goggles mod: read from shared memory | the `au_gyro` mod |
| [Head tracking](#head-tracking) | goggles side yes, a way out of the O4 open | USB host test |
| [Transmission settings](#transmission-settings) | partly | look at Race Mode in 16:9 |
| [Other cameras](#other-cameras) | swapping: very unlikely. USB camera: small second picture | none |

## The test that decides three of them

Can the O4's USB-C port act as a **host**, so that a device can be plugged into it?

For it: the kernels of both models have dual-role USB, a DJI switch for it (`TYPEC_DJI_OTG`) and the host driver, and `dji_sys` has code that sets the role. Our mods are allowed to open USB devices. The security policy is the same on both models here.
Open: whether this board has the port wired for it, and whether it supplies 5 V. If not, a powered adapter is needed.
Not in the kernel: USB sound, USB storage, and the usual USB-to-serial chips (FTDI, CP210x, CH340). USB serial of the "ACM" kind is in it, which is what flight controllers use.

The test: read the port's role files, then switch the role once with a powered hub attached, and look for the device. The role is only a setting in memory, so a restart brings the normal port back. While the port is a host, a computer cannot reach the unit over it.

## USB microphone

1. **Capture.** There is no USB sound driver, and the policy lets us load drivers only from DJI's system folder. So our mod reads the microphone itself through Linux's USB device files. DJI's `libusb.so` on the unit has the needed transfer type.
2. **Send.** The link has room, also in low power mode (36 KB/s at 3 %):

| Sound | KB/s |
|---|---|
| speech, 16 kHz, ADPCM | 8 |
| AAC, 64 kbit/s (an AAC encoder library is on the unit) | 8 |
| 16 kHz uncompressed | 32 |
| 48 kHz uncompressed | 96: raise the limit |

3. **Record on the goggles.** Use AAC in an `.m4a` file rather than MP3: it goes into the MP4 later without converting again. Each packet needs the O4's time, so that it can be lined up with the video.
4. **Live playback.** Depends on the Bluetooth mod; the checkout used here has none, and by TinkerGlass's notes the Goggles 3 has only a buzzer of its own. Bluetooth usually adds 100 to 200 ms, so the sound will trail the picture.

**Which microphone.** None has been tried on an O4. Buy one of the [tiny ready-made ones](#tiny-usb-microphones) first; the [chips](#sound-chips) are for a board of our own, or for recognising what is inside a product.

### Tiny USB microphones

Microphone, sound chip and plug in one piece, no sound card:

| Microphone | Size, weight | What is known | Verdict |
|---|---|---|---|
| **[Adafruit 3367, Mini USB Microphone](https://www.adafruit.com/product/3367)** | 22.2 x 18.3 x 7 mm, 2.2 g | needs no driver, about $6. Chip and sample rates are not stated | **first to try**: smallest, cheap, and the seller lasts. Most of its size is the USB-A plug: solder wires instead |
| [SunFounder USB mini microphone](https://docs.sunfounder.com/projects/pironman5/en/latest/pironman5_promax/hardware/usb_micphone.html) | 22 x 19 x 7 mm, 3 g | an older one of theirs [shows up as "CM108 Audio Controller"](http://wiki.sunfounder.cc/index.php?title=To_use_USB_mini_microphone_on_Raspbian) | same kind, and the chip is probably a known one |
| [SparkFun USB mini microphone dongle](https://www.sparkfun.com/usb-2-0-mini-microphone-dongle.html) | not stated where we looked | a buyer called an earlier one (Kinobo) very quiet | third choice |
| USB-C clip-on microphones for phones | 13 to 33 g by their listings | fits the O4's port without an adapter. Chips are not named, the numbers contradict each other | only after a look with `lsusb` |

Tiny boards with a microphone on them, which run a program of our own:

| Board | Size | What is known | Verdict |
|---|---|---|---|
| **[Seeed XIAO nRF52840 Sense](https://wiki.seeedstudio.com/XIAO_BLE/)** | 21 x 17.8 mm, USB-C | digital microphone on the board. [CircuitPython](https://docs.circuitpython.org/en/latest/shared-bindings/usb_audio/index.html) lists the board for USB sound (class 2, 16 kHz, 16 bit), marked experimental | **best for our own**: it could send finished 8 KB/s speech, see below |
| [Seeed XIAO ESP32S3 Sense](https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/) | 21 x 17.8 x 15 mm with its microphone board | digital microphone. Has Wi-Fi, which must stay off beside the video link | second choice, thicker |
| XIAO RP2040 or Raspberry Pi Pico with a separate PDM microphone | the board plus a small microphone board | [ready library with a USB microphone example](https://github.com/ArmDeveloperEcosystem/microphone-library-for-pico). The [ANAVI Dev Mic](https://cnx-software.com/2024/08/20/anavi-dev-mic-digital-omnidirectional-microphone-raspberry-pi-rp2040-mcu) is such a thing ready-made, but 35 x 34.5 mm | when the microphone should sit apart from the board |

**Why a board of our own is attractive:** it need not be a USB sound device at all. It can act as a USB serial port ("ACM"), and that driver *is* in the O4's kernel, unlike USB sound. It can also compress the speech itself. Then the O4 mod only reads a serial port and passes the bytes on. That is our conclusion, not tried.

On a drone, wind and motors matter more than the chip: put the microphone away from the propellers' air, behind foam, on something soft. An ordinary one may distort beside the motors.

### Sound chips

For ready-made ones: **USB Audio Class 1, full speed, 16 bit, 48 kHz or less** is the safest. We read the device ourselves, so class 2 at full speed is possible too, with more work.

| Chip | What its maker states | How to get it | Verdict |
|---|---|---|---|
| **C-Media CM108B** | [class 1.0, full speed, 16 bit, 48 kHz, no crystal](https://wmsc.lcsc.com/wmsc/upload/file/pdf/v2/lcsc/1902141615_Cmedia-CM108B_C371347.pdf) | small USB sound adapters with a 3.5 mm microphone socket | **first choice among the chips**: the microphone can sit away from the motors, behind foam |
| C-Media CM108 (older) | [the predecessor](https://mikrocontroller.net/attachment/192639/CM108_DataSheet_v1.6.pdf) | in many small USB microphones and adapters | easiest to buy ready-made |
| **3S SSS1629A5** | [class 1, full speed, 16 bit stereo, 44.1 and 48 kHz, no crystal](https://atta.szlcsc.com/upload/public/pdf/source/20180619/C96357_28E860C6639D993B1D6394698890E66A.pdf) | [Waveshare USB TO AUDIO](https://www.waveshare.com/wiki/USB_TO_AUDIO), two microphones on the board | good second choice, the chip is named by the seller. No external microphone, and its speaker amplifier is dead weight |
| TI PCM2912A | [full speed, mono microphone input with bias and amplifier, 16 bit, 8 to 48 kHz](https://www.ti.com/lit/gpn/PCM2912A); needs a crystal | for a board of our own | best documented; 16 kHz straight from the chip saves work. The class is not stated where we looked |
| C-Media CM6533 | [see its data sheet](https://wmsc.lcsc.com/wmsc/upload/file/pdf/v2/lcsc/1912111437_Cmedia-CM6533N_C371350.pdf) | USB headsets | suitable |
| C-Media HS-100B | [microphone amplifier, no crystal](https://wmsc.lcsc.com/wmsc/upload/file/pdf/v2/lcsc/1906061502_Cmedia-HS-100B_C371351.pdf) | USB headsets and adapters | probably suitable; class not checked |

- Sellers change chips without notice. Plug it into a Linux computer first: `lsusb -v` shows chip, class and formats in a minute, without risk for the O4. C-Media's have the vendor number `0d8c`.
- Avoid: "192 kHz / 24 bit" (may need class 2.0), wireless sets with a receiver, anything that needs an app.
- The two examples (DUNGZDUZ B0FP5534M6, LANDIBO B0D1P8P3CJ): no source names their chip. "Driver-free" in the LANDIBO listing's name suggests a standard class.

The O4 also has a sound device and a DJI microphone test script. No microphone or connector for one is known on this unit; probably a leftover of the shared software.

## Gyro

The camera program uses the gyro for stabilisation and writes motion data into the recording; [Gyroflow supports it](https://docs.gyroflow.xyz/app/getting-started/supported-cameras/dji). Ways to get it live. **Best: 5.** 1 works too, but late.

1. The motion chip's own log. It grows live and holds the camera's orientation 200 to 500 times a second, each with the number of its video frame. A mod only reads a file. About 0.25 s late. Read on a Pro .0800 on 30 Dec 2026; the layout is in [data.md](data.md#gyro-and-acceleration).
2. DJI's bus: the chip sends the samples to the camera program there, without the log's delay. Tested on 30 Dec 2026: the chip answers a program of ours and accepts its request, but sends the samples to the camera only. So this way needs our library in the camera program, see 3.
3. Our library inside the camera program, which passes on a copy of each message. DJI's own start script loads an add-on library the same way (`LD_PRELOAD=libdcam_hook.so`), so no DJI file has to change. Tried on 30 Dec 2026, **does not work** from a mod: SELinux refuses the camera's hardware to programs we start, and the camera does not recover from a restart until the whole unit restarts ([log](hardware-log.md#the-camera-program-with-a-library-of-ours-does-not-work-this-way)). It would have to be in place at the first start of the camera at power-on, where a mistake costs the picture on every start. Not planned.
4. The flight controller's own gyro over [USB](#flight-controller). Dropped: it sits too far from the camera.
5. The memory the motion chip shares with Linux. The chip's messages for the camera can be read there without touching the camera program: 200 messages a second, 0.2 ms old, on the bench ([data.md](data.md#gyro-and-acceleration)). Works on both models, also while filming: this is `au_gyro`.

Load: angles 200 times a second are 16 bytes each, 3 KB/s; raw gyro at 1 kHz 12 KB/s. Both fit.
For stabilising a screen cast the hard part is timing: each sample must be matched to its picture frame, to a few milliseconds. The frame number in the log should give that. The stabilised picture must be cropped. Rolling the PC side on recorded files first shows whether the timing is good enough.

## Temperature and low power

**Temperature: works,** offered by `au_stats`. DJI's system log on the Pro lists five sensors: main chip (`e3t`), radio chip (`s2`), radio amplifier (`rf`), memory (`nand`) and the board (`ntc`). In our tests on the bench they ran from 31 to 64 °C. The values come about every 6 seconds and look like tenths of a degree (`370` = 37.0 °C). Our mods can read the log.

The same log has `motor_status` and `temp_status` every 5 seconds. `motor_status` was 0 in all our tests, always with motors off, so its value when armed still has to be seen.

**Power mode: works,** offered by `au_stats` as `lowpower`.

**Switching: likely.** The camera service has a command to turn low power mode on and off, and low power is a video mode of its own (1080p at 30). Missing: the command's number, found by listening while the goggles' menu switches it.

Rules for the mod: only while `motor_status` is known and says off; back to normal at once on arming; two thresholds, so that it does not flip back and forth; if anything is unclear, do nothing. DJI's own protection stays in place: by [its FAQ](https://www.dji.com/o4-air-unit/faq) the unit switches itself off when too hot in standby, and in flight it warns, stops recording and lowers the bitrate. The mod would act earlier. DJI's radio manager also has scenes `auto_low_power_on` and `_off`; what triggers them is not known.

## Other cameras

**Swapping between O4 and O4 Pro: very unlikely.**
- Each kernel has a driver for its own sensor only. That is the only difference between the two kernels' settings: `OV48C40` in the Pro, `OV48B2Q` in the standard unit, whose files also name `IMX581`.
- The tuning files for picture quality are also there only for the own sensor.
- A dealer says the Pro camera [fits only the Pro](https://www.heliguy.com/blogs/knowledge-base/is-the-dji-o4-air-unit-pro-camera-module-compatible-with-the-o4-air-unit). DJI's FAQ does not say.

It would take a new sensor driver, tuning, and changes to DJI's system files. Do not try the plugs: the wiring is not known to match.

**Off-the-shelf cameras.** Analog or bare sensor cameras: no input for them. A USB camera, if host mode works: a small second picture over our messages, for example a rear view. Not as the flight picture: DJI's transmission only takes frames from its own camera program.

## Transmission settings

| Question | Answer |
|---|---|
| Retransmission off? | Not within reach. Repeating lost radio blocks happens in the radio chip's own firmware, and we do not touch that. No setting for it was found on the main chip |
| What does Race Mode change? | The goggles set `delay_level` from 1 to 2. The field has room for values up to 7. What 3 to 7 do, if anything, is unknown. A goggles mod could perhaps send them: only on the bench, and only after a look at DJI's code for them |
| Race Mode in 16:9? | Both shapes exist at 100 frames per second in the camera's tables, and DJI only says Race Mode [is fixed to 1080p at 100](https://www.dji.com/o4-air-unit/faq). After our Race Mode test the picture was 1440×1080. Not tested whether 16:9 is refused |
| Would 16:9 save bandwidth? | No. 1920×1080 has a third **more** pixels than 1440×1080. 4:3 is the lighter one. And the encoder fills the bandwidth it is given: shape changes quality, not load |
| Other levers | bitrate cap and intra refresh exist in the encoder's settings file. The file is DJI's; a change while running would need a bus command (likely, not found yet) |

DJI claims [15 ms at best](https://store.dji.com/product/dji-o4-air-unit-pro?vid=180741) for the Pro in Race Mode. At 100 frames per second one frame alone takes 10 ms, so little is left to win.

## Flight controller

**Taking over SBUS: no, as far as we can see.** The only trace on the main chip is one setting, `ext_fc_sbus_mode`, in the program that configures the radio chip. The serial ports DJI uses on the main chip go elsewhere (a log and an internal link). So the flight controller's SBUS and serial pins very probably end at the radio chip. SBUS also only goes one way.

**Better: USB cable from the O4 to the flight controller.** If host mode works, the flight controller appears as `/dev/ttyACM0` with a driver that is already in the kernel, on both models. Then a mod speaks MSP, Betaflight's own protocol, with no new driver there:
- read: attitude, raw gyro, battery, arming state, GPS, settings
- write: settings, and with [MSP override](https://betaflight.com/docs/wiki/guides/current/MSP-Companion-Computer-Control) single control channels

To check: Betaflight can refuse arming while something is connected over MSP; sources disagree on whether USB alone is enough. Test without propellers. Also: the USB ports of both are then taken, and it needs a small extra cable in the build.
Safety: read only at first. Never the stick channels; override only auxiliary channels the user picked. The radio receiver stays in charge.

DJI's bus also has commands that carry the flight controller's screen data and state to the camera program. Listening to those needs no cable. Likely, limited to what DJI passes on.

## Head tracking

**On the goggles: good.** TinkerGlass's hub already gives mods the head angles 100 times a second, so smoothing, scaling and limits are simple there. That part was host-tested by them, not confirmed on hardware.

**DJI's own path: not found.** Nothing in the O4's system files names head tracking, so we cannot say where it runs or whether values could be changed on the way.

**Our own path: likely.** Angles go over AU Comms (Tinkerglass mod), and the O4 passes them on. A question and its answer take about 10 ms at full power and 14 ms in low power mode. For head tracking the O4 would ask every 10 to 20 ms, which our speed test showed the link can carry. Add up to 10 ms for the sensor: about 20 to 40 ms until the O4 has the value. Whether that beats DJI's we cannot say without measuring DJI's.

**The way out of the O4** is the open part: over USB to the flight controller, as auxiliary channels that drive the camera servos.

## Order

1. Read temperature and motor state live. No risk, useful at once.
2. Look what role the USB port has. Reading only.
3. USB host test, with a powered hub and something simple.
4. If it works: flight controller first (driver is there), then microphone.
5. Listen for the low power command, then the automatic low power mod.

Steps 3 and 5 change something on the unit and need the owner's consent first.
