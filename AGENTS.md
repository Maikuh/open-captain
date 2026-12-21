# AGENTS.md

This file provides guidance to AI Agents when working with code in this repository.

Open Captain is MIT-licensed C firmware (Pico C SDK, RP2040) for the PaintAudio MIDI Captain, plus an Astro Starlight site that hosts the docs, a Svelte Preset Editor, and a MIDI Monitor.

## Commands

Host build and tests (no embedded toolchain needed):

```sh
cmake -S . -B build-host -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-host
ctest --test-dir build-host --output-on-failure
ctest --test-dir build-host -R storage --output-on-failure   # one suite: controller, storage, expression_inputs, jacks, segment_display, flash_disk, usb, calibration, display
./build-host/captain_check examples/*/page*.txt examples/*/supersetup/page*.txt
```

`tests/test_core.c` (the `controller` suite) runs every `test_*` function from `main()` with `assert`; there is no per-function filter, so comment out calls in `main()` to isolate one temporarily.

CI also runs the host tests with `-DCMAKE_C_COMPILER=clang -DCMAKE_C_FLAGS="-fsanitize=address,undefined -fno-sanitize-recover=all"` and fuzzes with `-DCAPTAIN_FUZZ=ON` (targets `captain_fuzz_setup` for page and track files and `captain_fuzz_midi` for controller input, Clang with libFuzzer only). Firmware CI installs the pinned Arm GNU toolchain and Pico SDK commit with `scripts/install-rp2040-toolchain.sh`.

Firmware (needs Pico SDK 2.2.0 with `lib/tinyusb` initialized and the Arm GNU toolchain):

```sh
cmake -S . -B build-rp2040 -G Ninja -DCAPTAIN_RP2040=ON -DCAPTAIN_DEVICE=10s \
  -DPICO_SDK_PATH="$PWD/pico-sdk" -DCMAKE_BUILD_TYPE=Release
cmake --build build-rp2040
python3 scripts/verify-release-uf2.py build-rp2040/firmware/open_captain_10s.uf2   # --ram for RAM trials
```

To flash a pedal in BOOTSEL (10s: hold footswitch 1 + rotary knob press at power-on), prefer `picotool` over copying to `RPI-RP2`. The drive does not mount on every host. The firmware has no picotool reset interface, so `-f` won't work and a person has to enter BOOTSEL. Flashing overwrites the user's device, so ask before loading.

```sh
picotool info -a
picotool save -a captain-backup.bin        # full flash backup, including the OPENCP setup volume
picotool load -v -x build-rp2040/firmware/open_captain_10s.uf2
```

Build options: `CAPTAIN_DEVICE` = `10s|lite8|mini6|nano4|duo|one|expsw` (non-10s requires `-DCAPTAIN_RAM_TRIAL=ON`), `CAPTAIN_RAM_TRIAL` (volatile SRAM drive, `no_flash` binary, `-Os`), `CAPTAIN_ENABLE_CHARGE` (NiMH charging trial, flash builds only), `CAPTAIN_USB_VID/PID` (default test IDs `1209:0001`). CI builds the full matrix in `.github/workflows/checks.yml`.

Site and browser tools (Bun version pinned in `package.json`):

```sh
bun install --frozen-lockfile
bun run dev            # Astro dev server
bun run typecheck      # svelte-check over TypeScript and Svelte, fails on warnings
bun run test           # unit tests in tests/*.ts, run with bun
bun run build          # static site into build-site/
bun x --no-install playwright install chromium
bun run test:browser   # Playwright tests, run with Node 22.18+ (type stripping) against build-site/
```

Pass test names to run part of the editor or site suite, such as `node tests/test_editor_browser.ts two-tabs`. Browser tests serve the built `build-site/` (`tests/site-server.ts`), so run `bun run build` after editor changes before `test:browser`. Set `CAPTAIN_SITE_BASE=/open-captain/` for both `build` and `preview` to check subpath links.

## Architecture

### Three layers share one parser and controller

- `src/` + `include/captain/` — portable C11 core (`captain_core`), compiled with `-Wall -Wextra -Wpedantic`. `config.c` parses SuperMode page files into `McPage` (fixed-size command lists indexed by `uint16_t`, index 0 = end of list). `controller*.c` is the runtime state machine: `controller.c` holds switch gestures, the command queue, pages, and LEDs; `controller_menu.c` the menu, page picker, settings editor, and encoder; `controller_track.c` Time Engine tracks and MIDI clock; `controller_feedback.c` incoming MIDI, key feedback, and Kemper Player; `controller_expression.c` expression pedals; `controller_live.c` state reports for the editor's live mode; `controller_ramp.c` CC ramps; `controller_thru.c` MIDI thru and long SysEx streaming. `src/controller_internal.h` is their private shared interface.
- `firmware/` — RP2040 platform: board GPIO, PIO pixels, ST7789 display (`display.c`) or the Duo/One 3-digit LCD (`segment_display.c`), background image (`background.c`), TinyUSB MIDI/HID/MSC (`usb.c`), FatFs setup volume (`storage.c` over `flash_disk.c` or `ram_disk.c`). `board_profile.h` and the `CAPTAIN_BOARD_*` defines select per-model pin maps and active keys.
- `editor/` — browser tools. The same C parser and controller are compiled to WASM and drive the editor's validation, page model, and device simulator.

The core never touches hardware. `McPlatform` (in `controller.h`) is a callback table for page/track loading, settings persistence, MIDI out, HID, and `show(McView)`. `firmware/main.c` wires it to storage, USB, and the board; host tests wire it to fakes. The controller produces an `McView` snapshot that each display driver renders. New hardware behavior usually means a controller change plus a new `McPlatform` callback or `McView` field.

Some `firmware/*.c` files (storage, ram_disk, flash_disk, expression_inputs, segment_display, usb, calibration, display) also build on the host against stub Pico headers in `tests/hal/`. The storage tests and fuzzer use the RAM-backed FAT volume.

`main.c` alternates between `play()` (performance loop under a watchdog) and `run_setup()` (USB mass-storage `OPENCP` drive). The setup drive holds `supersetup/pageN.txt` (up to 100 pages) and `timeengine/timetrackN.txt`. The persistent build keeps the setup volume at flash offsets `0x080000–0x0fffff` page history at `0x07f000`, and a write journal at `0x07c000–0x07efff` that makes each sector rewrite power-safe. `verify-release-uf2.py` fails if the image overlaps them.

### Firmware-to-editor WASM bridge

`editor/build-validator.py` compiles `src/{config,controller*,clock,midi,kemper,track}.c` plus `editor/validator.c` with WASI SDK 25.0 and embeds the result as base64 in the generated `editor/lib/validator-wasm.ts`. `validator.c` exposes exports and calls `editor.*` imports that `editor/lib/validator.ts` implements.

After changing any of those C sources or their headers (adding a controller unit also means adding it to `build-validator.py` and `captain_core` in `CMakeLists.txt`), regenerate it:

```sh
python3 editor/build-validator.py /path/to/wasi-sdk-25.0
```

CI rebuilds it and fails on any diff. Never hand-edit `validator-wasm.ts`.

The editor renders from the firmware's page model but edits page files line by line with `editor/lib/page-text.ts`. `tests/test_editor_parity.ts` checks that both read every shipped preset the same way, so parser syntax changes need matching `page-text.ts` changes.

### Editor and site

- `editor/lib/` — framework-free typed modules (models, page text, zip, MIDI messages, validator, setup files). `tsconfig.json` typechecks all of `editor/` including components, and `tests/*.ts`. Astro files are not typechecked.
- `editor/preset/` — Preset Editor. `preset-controller.ts` holds the commands over `EditorState` (`*.svelte.ts` runes state): pages, history, validation, autosave to `localStorage`, setup apply via File System Access. Components are Svelte 5.
- `editor/monitor/` — MIDI Monitor (Web MIDI).
- `scripts/preset-mcp.ts` — stdio MCP server over `editor/lib/preset-tools.ts`, which edits page text and runs the WASM validator and simulator. It takes and returns text and never writes files.
- `site/` is Astro's `srcDir`. Docs are Markdown in `site/content/docs/docs/`. The sidebar list is in `astro.config.mjs`. `site/pages/{editor,monitor}/index.astro` mount the Svelte islands. `site/plugins/site-links.mjs` rewrites repo-relative links (`x.md` → `x/`, links to example files) so docs can link like the repo does. `legacy-redirects.mjs` keeps the old VitePress `/docs/x.html` URLs working.
- `engineering/web-migration.md` records the VitePress → Astro/Svelte migration plan and decisions.

## Project conventions

- Preset syntax follows PaintAudio FW5 SuperMode. Example pages in `examples/` must pass `captain_check` and are also fuzz seeds and editor parity fixtures.
- Code is written from observed interfaces and public protocol references (`engineering/firmware-notes.md` records the evidence). Don't add stock firmware binaries or extracted data to the tree.
- `engineering/firmware-notes.md` and `ROADMAP.md` track what is verified offline vs. on hardware. Update them when hardware status changes.
- Release: bump `CAPTAIN_VERSION` in the root `CMakeLists.txt` and push a matching `vX.Y.Z` tag (CMake rejects a mismatched `CAPTAIN_RELEASE_TAG`, and builds without one show a `+dev` version). Release notes are grouped from conventional commit subjects, so keep commit subjects conventional (`feat(editor): …`, `fix(firmware): …`).
- PR checklist (`.github/pull_request_template.md`): host tests, `captain_check`, `bun run test` if `editor/` changed, and the hardware variant and install type (persistent or RAM trial) if tested on a pedal.
