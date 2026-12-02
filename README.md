# Open Captain

Open Captain is independent, MIT-licensed C firmware for the ten-switch PaintAudio MIDI Captain. It focuses on SuperMode and uses a single firmware image for Gold, Blue, and STD.

- Configure footswitch gestures, MIDI messages, RGB rings, and presets in SuperMode.
- Send and receive MIDI, SysEx, and clock over USB or DIN. Gold and Blue can use the built-in wireless MIDI radio.
- Use the rotary menu, English display, expression pedal calibration, Time Engine, and optional Kemper Profiler Player feedback.

The Gold has been tested with a live rig. See the [compatibility report](docs/compatibility.md) and [roadmap](ROADMAP.md) for checks still open on other hardware and hosts. Battery charging is disabled in the standard firmware.

## Installation

1. Download `open_captain.uf2` from this repository’s **Releases** page.
2. Back up the pedal’s configuration. If you’re switching from stock FW5, keep the matching PaintAudio UF2 and a copy of the entire stock configuration drive. If you’re updating Open Captain, back up `OPENCP`.
3. Open the `RPI-RP2` boot drive. From stock FW5, follow PaintAudio’s HTML updater instructions for the ten-switch model. From Open Captain, power the pedal fully off, then hold **footswitch 1 + rotary knob press** while powering it on.
4. Copy `open_captain.uf2` to `RPI-RP2`. Let the pedal reboot with the controls released.

If the first boot reports **Setup drive unavailable**, see [first-boot troubleshooting](docs/recovery.md#check-the-first-boot-after-an-update). To return to FW5, follow the [stock recovery guide](docs/recovery.md#restore-stock-after-a-persistent-installation).

## Usage

### Presets and USB Setup

Press the rotary knob to open the [menu](docs/supermode.md#rotary-menu). **Page Picker** changes presets. **USB Setup** mounts the `OPENCP` configuration drive. Copy presets to `supersetup/pageN.txt` and recordings to `timeengine/timetrackN.txt`, then eject `OPENCP` and hold **E** to return to SuperMode. You can also hold **1** at power-on to open USB Setup.

Start with an existing FW5 SuperMode preset or the [example presets](examples/). From a local copy of the repository, open `editor/index.html` to edit and validate presets, learn MIDI sequences, or back up a setup. Open `editor/midi-monitor.html` to inspect or send USB MIDI and SysEx. See the [SuperMode guide](docs/supermode.md) for the full workflow.

### MIDI and performance

- Use **Menu → MIDI Clock** to send clock or follow a host. See [MIDI Clock and tap tempo](docs/supermode.md#midi-clock).
- Use **Menu → Exp Calibration** to calibrate either expression input. The [display settings](docs/supermode.md#display-and-expression) cover themes, the expression meter, and the battery icon.
- Use the [USB and DIN MIDI guide](docs/supermode.md#bidirectional-midi-and-sysex) for host control, SysEx, and forwarding.
- On Gold or Blue, select **Menu → Wireless MIDI → On** for the session. Every boot starts in wired DIN mode. See the [MIDI Mate pairing guide](docs/gold-radio.md).
- Use the [Kemper Player preset](docs/supermode.md#kemper-profiler-player) for rig names, effect states, and tuner feedback.

## Build from source

Install CMake, Ninja, and the Arm GNU embedded toolchain. Use Pico SDK 2.2.0 with TinyUSB initialized. The SDK builds or finds `pioasm` and `picotool`. [Pico SDK](https://github.com/raspberrypi/pico-sdk/tree/2.2.0)

```sh
git clone --depth 1 --branch 2.2.0 https://github.com/raspberrypi/pico-sdk.git
git -C pico-sdk submodule update --init --depth 1 lib/tinyusb

cmake -S . -B build-rp2040 -G Ninja \
  -DCAPTAIN_RP2040=ON \
  -DPICO_SDK_PATH="$PWD/pico-sdk" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-rp2040
```

The firmware is `build-rp2040/firmware/open_captain.uf2`. If the compiler is outside your `PATH`, set `PICO_TOOLCHAIN_PATH` to its installation directory. Local builds default to the private test USB IDs `1209:0001`. For distribution, set `CAPTAIN_USB_VID` and `CAPTAIN_USB_PID` to an assigned pair. [pid.codes test PID](https://pid.codes/1209/0001/)

### Optional builds

- **RAM trial** uses volatile storage and leaves the firmware in flash intact. Use the same build flags with `-B build-ram -DCAPTAIN_RAM_TRIAL=ON`. The result is `build-ram/firmware/open_captain_ram_trial.uf2`. Follow the [RAM trial instructions](docs/recovery.md#try-open-captain-without-replacing-fw5).
- **NiMH charging trial** has a separate build flag and preset. See the [charging trial guide](docs/compatibility.md#charging-trial) and [remaining hardware checks](TODO.md#charging-trial).

## Contributing

Use the [roadmap](ROADMAP.md) and [compatibility report](docs/compatibility.md) to find open work. For hardware reports, include the pedal variant, firmware version, and steps to reproduce.

Portable C lives in `src/`, RP2040 drivers and USB/storage code in `firmware/`, and the browser tools in `editor/`.

### Tests

The host tests and preset checker work without the embedded toolchain. The editor tests require Node.js.

```sh
cmake -S . -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host
ctest --test-dir build-host --output-on-failure
./build-host/captain_check examples/supersetup/page0.txt
node tests/test_editor_validator.cjs
node tests/test_midi_monitor.cjs
```

### Publishing a release

Set the repository’s GitHub Actions variables `CAPTAIN_USB_VID` and `CAPTAIN_USB_PID` to the assigned IDs, with `0x` followed by four hex digits. Update `CAPTAIN_VERSION` in `CMakeLists.txt`, then push a new matching `vMAJOR.MINOR.PATCH` tag. The [release workflow](.github/workflows/release.yml) runs the tests, verifies that the persistent UF2 ends before the setup volume, and creates a GitHub Release with `open_captain.uf2` and its SHA-256 in the release notes.

## License

Open Captain is [MIT licensed](LICENSE). The firmware uses [FatFs](third_party/fatfs/README.md), and the Pico SDK supplies TinyUSB.
