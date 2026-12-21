# Open Captain

[![CI](https://img.shields.io/github/actions/workflow/status/Maikuh/open-captain/checks.yml?branch=main&label=CI)](https://github.com/Maikuh/open-captain/actions/workflows/checks.yml?query=branch%3Amain)
[![Latest release](https://img.shields.io/github/v/release/Maikuh/open-captain)](https://github.com/Maikuh/open-captain/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/Maikuh/open-captain/total)](https://github.com/Maikuh/open-captain/releases)
[![License: MIT](https://img.shields.io/github/license/Maikuh/open-captain)](LICENSE)

<p align="center">
  <a href="https://maikuh.github.io/open-captain/"><img src=".github/captain-10s.svg" alt="Drawing of the ten-switch MIDI Captain running Open Captain" width="720"></a>
</p>

Open Captain is independent, MIT-licensed C firmware for the PaintAudio MIDI Captain. It focuses on SuperMode and uses a single 10s firmware image for Gold, Blue, and STD. Lite 8, Mini 6, Nano 4, Duo, One, and the EXP/SW Captain have experimental RAM trials.

Visit the [Open Captain website](https://maikuh.github.io/open-captain/) for documentation, the Preset Editor, and the MIDI Monitor.

- Configure footswitch gestures, MIDI messages, RGB rings, and presets in SuperMode.
- Send and receive MIDI, SysEx, and clock over USB or DIN. Gold and Blue can use the built-in wireless MIDI radio.
- Use the rotary menu, English display, expression pedal calibration, Time Engine, and optional Kemper Profiler Player feedback.

The Gold has been tested with a live rig. See [Features](https://maikuh.github.io/open-captain/docs/features/) for the stock FW 5.x comparison and [Compatibility](https://maikuh.github.io/open-captain/docs/compatibility/) for tested devices. Battery charging is disabled in the standard firmware.

## Installation

Back up the pedal's configuration and keep a copy of the factory UF2 before installing on a 10s. Get `open_captain_10s.uf2` from [GitHub Releases](https://github.com/Maikuh/open-captain/releases) when available, or [build it from source](#build-from-source). Follow the [installation guide](https://maikuh.github.io/open-captain/docs/getting-started/) for the bootloader steps and your first preset. For Lite 8, Mini 6, Nano 4, Duo, One, or EXP/SW, use the [model-specific RAM trial](https://maikuh.github.io/open-captain/docs/recovery/#build-a-ram-trial).

If you need to reinstall FW5, follow the [stock recovery guide](https://maikuh.github.io/open-captain/docs/recovery/#restore-stock-after-a-persistent-installation).

## Usage

### Presets and USB Setup

Press the rotary knob to open the [menu](https://maikuh.github.io/open-captain/docs/supermode/#rotary-menu). **Page Picker** changes presets. **USB Setup** mounts the `OPENCP` configuration drive. Copy presets to `supersetup/pageN.txt` and recordings to `timeengine/timetrackN.txt`, then eject `OPENCP` and hold **E** to return to SuperMode. You can also hold **1** at power-on to open USB Setup.

Start with an existing FW5 SuperMode preset or the [example presets](https://maikuh.github.io/open-captain/docs/examples/). Use the [Preset Editor](https://maikuh.github.io/open-captain/editor/) for editing, validation, MIDI Learn, and setup backups, and the [MIDI Monitor](https://maikuh.github.io/open-captain/monitor/) to inspect and send USB MIDI and SysEx. See the [SuperMode guide](https://maikuh.github.io/open-captain/docs/supermode/) for the full workflow.

### MIDI and performance

- Use **Menu → MIDI Clock** to send clock or follow a host. See [MIDI Clock and tap tempo](https://maikuh.github.io/open-captain/docs/supermode/#midi-clock).
- Use **Menu → Track Start** to [loop a recorded MIDI phrase for 1, 2, or 4 bars](https://maikuh.github.io/open-captain/docs/supermode/#loop-a-time-engine-track).
- Use **Menu → Exp Calibration** to calibrate either expression input. The [display settings](https://maikuh.github.io/open-captain/docs/supermode/#display-and-expression) cover themes, the expression meter, and the battery icon.
- Use the [USB and DIN MIDI guide](https://maikuh.github.io/open-captain/docs/supermode/#bidirectional-midi-and-sysex) for host control, SysEx, and forwarding.
- On Gold or Blue, select **Menu → Wireless MIDI → On**. The installed firmware remembers your choice across reboots. See the [MIDI Mate pairing guide](https://maikuh.github.io/open-captain/docs/gold-radio/).
- Use the [Kemper Player preset](https://maikuh.github.io/open-captain/docs/supermode/#kemper-profiler-player) for rig names, effect states, and tuner feedback.

## Build from source

Install CMake, Ninja, and the Arm GNU embedded toolchain. Use Pico SDK 2.2.0 with TinyUSB initialized. The SDK builds or finds `pioasm` and `picotool`. [Pico SDK](https://github.com/raspberrypi/pico-sdk/tree/2.2.0)

```sh
git clone --depth 1 --branch 2.2.0 https://github.com/raspberrypi/pico-sdk.git
git -C pico-sdk submodule update --init --depth 1 lib/tinyusb

cmake -S . -B build-rp2040 -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_DEVICE=10s \
  -DPICO_SDK_PATH="$PWD/pico-sdk" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-rp2040
```

The firmware is `build-rp2040/firmware/open_captain_10s.uf2`. If the compiler is outside your `PATH`, set `PICO_TOOLCHAIN_PATH` to its installation directory. Local builds default to the private test USB IDs `1209:0001`. For distribution, set `CAPTAIN_USB_VID` and `CAPTAIN_USB_PID` to an assigned pair. [pid.codes test PID](https://pid.codes/1209/0001/)

### Flash with picotool

`picotool` talks to the RP2040 boot ROM over USB, so you can skip dragging the UF2 onto the `RPI-RP2` drive. This also works when the drive never mounts. Install it with `brew install picotool` on macOS or your distribution's package. On Linux, install its udev rules or run it with `sudo`. [picotool](https://github.com/raspberrypi/picotool)

Put the pedal in BOOTSEL first. On a 10s running Open Captain, hold **footswitch 1 + rotary knob press** at power-on. Otherwise, follow the [installation guide](https://maikuh.github.io/open-captain/docs/getting-started/). Open Captain doesn't expose picotool's reset interface, so `picotool -f` can't reboot a running pedal into BOOTSEL.

```sh
picotool info -a                                    # confirm the pedal is connected in BOOTSEL
picotool save -a captain-backup.bin                 # back up all of flash: firmware and setup drive
picotool load -v -x build-rp2040/firmware/open_captain_10s.uf2
```

`-v` verifies the write and `-x` reboots into the new firmware. A RAM trial UF2 loads the same way and runs from RAM without touching flash. To restore the backup, enter BOOTSEL and run `picotool load -v -x captain-backup.bin`. BIN files load at `0x10000000` by default.

### Optional builds

- **RAM trials** for 10s, Lite 8, Mini 6, Nano 4, Duo, One, and EXP/SW use volatile storage. Follow the [copy-and-paste RAM trial builds](https://maikuh.github.io/open-captain/docs/recovery/#build-a-ram-trial) to build and verify the UF2 for your model.
- **NiMH charging trial** has a separate build flag and preset. See the [charging trial guide](engineering/firmware-notes.md#charging-trial) and [remaining hardware checks](ROADMAP.md#charging-trial).

## Contributing

Use the [roadmap](ROADMAP.md) and [firmware notes](engineering/firmware-notes.md) to find open work. For hardware reports, include the pedal variant, firmware version, and steps to reproduce.

Portable C lives in `src/`, RP2040 drivers and USB/storage code in `firmware/`, and the browser tools in `editor/`.

### Tests

The host tests and preset checker work without the embedded toolchain. Use Bun to run the browser-tool tests. `test:browser` runs its TypeScript files directly with Node, so it needs Node 22.18 or newer.

```sh
cmake -S . -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host
ctest --test-dir build-host --output-on-failure
./build-host/captain_check examples/*/page*.txt examples/*/supersetup/page*.txt
bun run typecheck
bun run test
bun run build
bun x --no-install playwright install chromium
bun run test:browser
```

The editor's validator and simulator use the included `editor/lib/validator-wasm.ts`. After changing the firmware's parser or controller, regenerate it with `python3 editor/build-validator.py /path/to/wasi-sdk` using [WASI SDK 25.0](https://github.com/WebAssembly/wasi-sdk/releases/tag/wasi-sdk-25).

### Docs and browser tools

The Astro Starlight site shares its navigation, search, and light and dark themes across the docs, Preset Editor, and MIDI Monitor. Docs live in `site/content/docs/`; the tools live in `editor/`. Use the Bun version pinned in `package.json`.

```sh
bun install --frozen-lockfile
bun run dev
```

Run `bun run build` to generate the static site in `build-site/`. To preview it from a repository subpath, set the same prefix for both commands.

```sh
CAPTAIN_SITE_BASE=/open-captain/ bun run build
CAPTAIN_SITE_BASE=/open-captain/ bun run preview
```

The first time you set up the repository on GitHub, select **Settings → Pages → Source → GitHub Actions**. Run [Publish Open Captain site](https://github.com/Maikuh/open-captain/actions/workflows/pages.yml) from the Actions tab for the first deployment. Afterwards, each push to `main` publishes once its checks pass. The workflow reads the base path and repository URL from GitHub.

### Publishing a release

Set the repository’s GitHub Actions variables `CAPTAIN_USB_VID` and `CAPTAIN_USB_PID` to the assigned IDs, with `0x` followed by four hex digits. Update `CAPTAIN_VERSION` in `CMakeLists.txt`, then push a new matching `vMAJOR.MINOR.PATCH` tag. The firmware release workflow (`.github/workflows/release.yml`) reuses the checks `main` ran on the tagged commit, or runs them if there are none. It then runs the host tests, verifies that the persistent UF2 ends before the setup volume, and creates a GitHub Release with `open_captain_10s.uf2`. The release notes include its SHA-256 and a changelog grouped from the conventional commit subjects since the previous tag.

## License

Open Captain is [MIT licensed](LICENSE). The firmware uses [FatFs](third_party/fatfs/README.md), and the Pico SDK supplies TinyUSB. Release firmware notices are in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
