# Open Captain

Open Captain is independent, MIT-licensed C firmware for the ten-switch PaintAudio MIDI Captain. Version 0.2.23 focuses on **SuperMode**, with an English display, a USB setup drive, wired and USB MIDI with clock send and receive, USB HID, 30 RGB LEDs, two calibratable expression inputs, and the encoder. Kemper Profiler Player support can be enabled on an individual SuperMode preset.

Start with the [RAM trial and recovery guide](docs/recovery.md) to try the display and USB drive without replacing stock firmware. See the [roadmap](ROADMAP.md) for hardware checks and deferred features.

## Build

Use CMake, Ninja, the Arm GNU embedded toolchain, and Raspberry Pi Pico SDK 2.2.0 with its TinyUSB submodule. Select the RP2040 target and point CMake at the SDK checkout. The SDK builds or finds its matching `pioasm` and `picotool`.

```sh
git clone --depth 1 --branch 2.2.0 https://github.com/raspberrypi/pico-sdk.git
git -C pico-sdk submodule update --init --depth 1 lib/tinyusb

cmake -S . -B build-rp2040 -G Ninja \
  -DCAPTAIN_RP2040=ON \
  -DPICO_SDK_PATH="$PWD/pico-sdk" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-rp2040
```

The persistent image is `build-rp2040/firmware/open_captain.uf2`. To build the RAM trial, use the same flags with `-B build-ram -DCAPTAIN_RAM_TRIAL=ON`. Its output is `build-ram/firmware/open_captain_ram_trial.uf2`. If the compiler is outside your PATH, pass its installation directory in `PICO_TOOLCHAIN_PATH`. For private USB testing the build defaults to VID/PID `1209:0001`. Use an assigned pair via `CAPTAIN_USB_VID` and `CAPTAIN_USB_PID` before distributing binaries. [Pico SDK](https://github.com/raspberrypi/pico-sdk/tree/2.2.0) · [pid.codes test PID](https://pid.codes/1209/0001/)

Gold, Blue, and STD use the same persistent UF2. Every boot starts with wired DIN MIDI. On Gold or Blue, choose **Menu → Wireless MIDI → On** to use the built-in radio for the session. Keep it **Off** on STD. Follow the [wireless MIDI guide](docs/gold-radio.md) to check pairing and both directions with a stock MIDI Mate.

The default flash and RAM builds keep battery charging off. See the [NiMH charging trial](docs/compatibility.md#charging-trial) for the separate test build and the SuperMode preset that opts in.

Host tests and the configuration checker run without an embedded toolchain.

```sh
cmake -S . -B build-host -G Ninja
cmake --build build-host
ctest --test-dir build-host --output-on-failure
./build-host/captain_check examples/supersetup/page0.txt
```

### Bench packages

**Open Captain bench build** runs on pushes and pull requests to `main` and can also be started from the **Actions** tab. It runs the C and editor tests, checks example presets, and verifies the RP2040 UF2 block headers and addresses. The persistent image must end before the setup volume, and the RAM trial must fit in SRAM.

Download and extract `open-captain-bench.zip` from a successful run's **Artifacts** section. It contains both UF2s in `firmware/`, their SHA-256 checksums in `SHA256SUMS.txt`, the offline editor at `editor/index.html`, example presets, and the [recovery guide](docs/recovery.md). In a public repository, configure the assigned `CAPTAIN_USB_VID` and `CAPTAIN_USB_PID` as GitHub Actions repository variables, each as `0x` followed by four hex digits. Public runs without the pair still build and verify both UF2s and upload `open-captain-editor.zip` with the editor and guides. Private repositories can use the default test pair for their bench artifacts.

To reproduce the packages locally, install Node.js and Python 3 alongside the build tools above and run `PICO_SDK_PATH="$PWD/pico-sdk" bash scripts/build-bench.sh`. The script writes both ZIPs under `build-bench/`. With the default USB IDs, use the firmware for private bench testing.

## Firmware updates

While stock FW5 is installed, use PaintAudio's HTML updater to enter `RPI-RP2`. Once Open Captain is installed, power off, hold **footswitch 1 + encoder push**, and power on with both held. See the [BOOTSEL and rollback steps](docs/recovery.md#enter-bootsel-from-open-captain).

## SuperMode and USB setup

In the persistent build, a normal boot enters SuperMode and restores the saved page. Choose **USB Setup** in the rotary menu to open the `OPENCP` configuration drive. Copy presets to `supersetup/pageN.txt` and recordings to `timeengine/timetrackN.txt`. Eject `OPENCP` and hold **E** to reload the files and return to play. You can also hold **1** at power-on to open USB Setup. For a missing drive, hold **1 + E** for two seconds at power-on to create it.

Configuration labels follow the footswitch positions, with `1` through `5` across the top and `A` through `E` across the bottom. Start from an existing FW5 SuperMode page or the [example page](examples/supersetup/page0.txt). The parser accepts `short_dwN`, `longN`, `short_upN`, and `long_upN` with matching `_name` fields. Adjacent commands run in order. Use `[preset][value_inc]` and `[preset][value_dec]` to assign page navigation. A long hold runs the down and long actions before long release.

Open the [offline preset editor](editor/index.html) in a browser to edit multiple pages, [learn MIDI sequences](docs/supermode.md#learn-a-midi-sequence), check firmware syntax and page navigation, and [back up or compare a complete setup](docs/supermode.md#back-up-or-restore-a-setup). See the [SuperMode guide](docs/supermode.md) for the editor workflow, tap tempo, expression mapping, and bidirectional MIDI and SysEx.

The [MIDI monitor](editor/midi-monitor.html) shows USB MIDI traffic and port changes. It can send CC, Program Change, raw SysEx, switch gestures, timed taps, and RGB feedback. Use **Test switch** in the editor to prefill a target.

Press the rotary knob to open the [rotary menu](docs/supermode.md#rotary-menu). Set `page_load_cc` on a destination page to notify your MIDI host when it loads.

Copy the [Kemper Player example](examples/kemper-player/page0.txt) to a free `supersetup/pageN.txt` slot. The `kemper_player = [on]` setting enables bidirectional Player feedback for that page. The example maps keys **1–5** to five slots, **A/B** to banks, **C/E** to effects, and **D** to tap tempo or tuner. It uses MIDI channel 1. Both MIDI directions are needed for rig names, effect state and tuner feedback.

External MIDI control uses CCs 1–10 for gestures, 16–19 for Time Engine, 20 for direct page selection, and 21–30 for cycle steps. CCs are filtered on `externalmidicontrolch`. The PaintAudio RGB SysEx message is channel-less. For example, this sends amber to the three LEDs under E.

```text
F0 00 04 10 0A 7F 50 00 7F 50 00 7F 50 00 F7
```

The message starts with the PaintAudio manufacturer ID `00 04 10`, then switch number 10 and three seven-bit red/green/blue triplets. The firmware scales the decoded RGB levels by the page's brightness. The setting is volatile. See §11.5 of the English command specification in the factory archive. [PaintAudio firmware downloads](https://paintaudio.com/pages/surports)

### Performance display

The page name is the header. By default the center shows the last named action on a Control Change page, or the program number on a page with Program Change assignments or Kemper Player enabled. On a page that shows actions, the main readout appears after the first named action. With Kemper rig-name feedback, the rig name takes precedence over the local action label.

Set any of these independently in the page's `[GlobalSetup]` section.

| Setting | Values |
| --- | --- |
| `display_mode` | `[auto]` (default), `[action]` for a large label, or `[program]` for a large program number. Program formatting follows `display_number_ABC` and `display_bank_offset`. |
| `display_theme` | `[classic]` (default, blue-green accents) or `[amber]` (warm gold accents). The palette also applies to the tuner. |
| `display_expression` | `[on]` (default) or `[off]`. The meter appears after a detected pedal moves and hides when there is no active reading. [Calibrate heel and toe](docs/supermode.md#calibrate-an-expression-pedal) to match your pedal's travel. |
| `display_battery` | `[off]` (default) or `[on]` to show the battery icon in the lower left. The fill follows the sensed voltage from 2.0 to 3.0 V. In the charging trial, a bolt indicates that the charger output is enabled. |
| `debug_power` | `[off]` (default) or `[on]` to show estimated GP26 and GP29 sense voltages in the footer. Also available as **Power readings (debug)** in the editor. |

Tap switches show BPM after two taps. A short segment below the header lights while a physical footswitch is held. An unavailable drive or invalid preset has its own footer message. See [first-boot troubleshooting](docs/recovery.md#check-the-first-boot-after-an-update).

## Source layout

- `src/` has portable C for parsing, controller behavior, MIDI framing, and Kemper messages.
- `firmware/` has RP2040 GPIO, UART, PIO, display and flash drivers, plus the TinyUSB interfaces and FAT data store.
- `tests/` exercises the portable behavior and the production file store against a simulated disk.
- `third_party/fatfs/` contains ChaN FatFs under its upstream terms. The Pico SDK supplies TinyUSB.

Start with the [evidence and compatibility report](docs/compatibility.md) when changing firmware behavior.
