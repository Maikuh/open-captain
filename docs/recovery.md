# RAM trial and stock recovery

## Try Open Captain without replacing FW5

The **RAM trial** runs from RP2040 SRAM and uses a 64 KiB setup drive in memory. A complete power cycle discards the trial and boots the installed firmware. The Mini 6 and Nano 4 trials are built from community hardware maps and still need physical verification. [RP2040 datasheet §2.8.4](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf#page=144)

### Build a RAM trial

Install Git, CMake, Ninja, Python 3, and Arm GNU Toolchain for `arm-none-eabi`. Make sure `arm-none-eabi-gcc` is on your `PATH`. Run these commands from the root of your Open Captain clone in a shell such as Bash or Zsh. If you already have Pico SDK 2.2.0 with TinyUSB initialized, set `PICO_SDK_PATH` to its absolute path and skip the clone.

```sh
git clone --depth 1 --branch 2.2.0 https://github.com/raspberrypi/pico-sdk.git ../pico-sdk &&
git -C ../pico-sdk submodule update --init --depth 1 lib/tinyusb &&
export PICO_SDK_PATH="$(cd ../pico-sdk && pwd)"
```

Run the block for your device. The last command checks every UF2 block and confirms that the image targets SRAM. Copy the file only after this check passes.

#### MIDI Captain 10s (Gold, Blue, STD)

```sh
cmake -S . -B build-ram-10s -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=10s \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-10s &&
python3 scripts/verify-release-uf2.py --ram build-ram-10s/firmware/open_captain_10s_ram_trial.uf2
```

#### MIDI Captain Mini 6

```sh
cmake -S . -B build-ram-mini6 -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=mini6 \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-mini6 &&
python3 scripts/verify-release-uf2.py --ram build-ram-mini6/firmware/open_captain_mini6_ram_trial.uf2
```

#### MIDI Captain Nano 4

```sh
cmake -S . -B build-ram-nano4 -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=nano4 \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-nano4 &&
python3 scripts/verify-release-uf2.py --ram build-ram-nano4/firmware/open_captain_nano4_ram_trial.uf2
```

### Run the trial

1. On stock FW5, hold **1** at power-on to mount the stock setup drive. Back up its entire contents and keep the factory UF2 for your exact model.
2. Open `MIDICAPTAINBOOT.HTML` from the matching PaintAudio FW5 package in desktop Chrome or Edge. Click **BOOT**, select the pedal's serial port, and connect. When the **`RPI-RP2`** drive appears, copy the verified `*_ram_trial.uf2` for your model to it. On macOS, drag the file onto the drive in Finder. [PaintAudio downloads and update instructions](https://paintaudio.com/pages/surports)
3. Wait for the trial screen and the **`OPENCP`** drive. For the first run, use the built-in Programs and Effects pages. Eject the drive in Finder or Explorer, then hold **E** on the 10s or **B** on the Mini 6 and Nano 4 for about one second. The pedal reconnects as a MIDI and HID device.
4. Tap each switch and check that its display segment responds. Program switches in the built-in Programs page also send Program Change over USB. Press the rotary knob on the **10s** or hold **B** on the **Mini 6** or **Nano 4** to open the menu. Use **Page Picker** to try Effects and **USB Setup** to check that the drive mounts again.
5. Turn off or disconnect **all** power sources, including USB, external DC, and batteries, then power on normally. Confirm that stock firmware and the original setup return. Save any trial presets before powering off if you want to keep them.

On the **10s**, eject `OPENCP`, then hold **footswitch 2 + encoder push** for about one second to try [expression calibration](supermode.md#calibrate-an-expression-pedal).

### Mini 6 and Nano 4 controls

On the built-in pages, hold **B** to open the menu. Tap **1** or **2** to move, **A** to select, and **B** to go back. To keep that shortcut when uploading a custom preset, assign `long1 = [menu]` under `[keyB]` before copying the page to `OPENCP/supersetup/`.

The Mini 6 uses **1–3** and **A–C**. The Nano 4 uses **1–2** and **A–B**. Select those labels in the editor and MIDI Monitor. The trials use the same preset labels and MIDI switch IDs as the 10s for their available switches.

## Enter BOOTSEL from Open Captain

Use this shortcut on the **10s**.

1. Eject `OPENCP` if it is mounted and power the pedal fully off.
2. Hold **footswitch 1** and **press the rotary encoder knob down**. Keep both controls held while powering on.
3. Open Captain briefly shows **BOOTSEL** and **RPI-RP2**, then hands over to the RP2040 boot ROM. The screen may go dark at that point. Release both controls when **`RPI-RP2`** appears in Finder. If `OPENCP` appears, power off and try again with the encoder button pressed before power-on.

Use this shortcut for an Open Captain update or stock rollback. Footswitch **1** by itself opens the configuration drive. After ejecting `OPENCP`, hold **E** to return to SuperMode. PaintAudio's HTML updater uses the stock firmware's USB serial interface.

## Check the first boot after an update

Once the UF2 has copied, let the pedal reboot with its switches and encoder released. Note the page name and any warning on screen before power cycling.

- Hold a performance footswitch. Its segment just beneath the header should light, ordered **1–5**, then **A–E**. This tests local input independently of MIDI. If it lights, try a switch with a known assignment and check the MIDI host for its message.
- **Check setup files** means a preset could not be loaded. The firmware tries other available pages and can run the built-in Programs page. To repair a preset, boot holding **1**, copy the page off `OPENCP`, and run the host checker to find the rejected line.
- **Setup drive unavailable** means the performance build could not mount its Open Captain setup volume. Try USB Setup with **1** and check whether Finder or Explorer sees `OPENCP`. To create a fresh setup volume, power on holding **1 + E** for two seconds. Use this after making a backup, since it formats the setup volume.

If a press segment stays dark, record the page name or setup-screen text and whether it is the automatic reboot straight from `RPI-RP2` or a later cold boot.

## What independent BOOTSEL access means

BOOTSEL is the RP2040's built-in USB loader. Entry is **independent** when it works even if the application stored in flash fails to start. An internal **BOOTSEL** or **BOOT** button on the RP2040 module is the usual method reported for MIDI Captain units. Hold that button while connecting USB to a fully powered-off device and release it once `RPI-RP2` appears. The internal layout of your specific unit has yet to be checked. [Raspberry Pi BOOTSEL documentation](https://www.raspberrypi.com/documentation/microcontrollers/pico-series.html) · [MIDI Captain community hardware recovery guide](https://github.com/MC-Music-Workshop/midi-captain-max/blob/64c58fced71728423c20baad501078cd7f803ecd/docs/recovery-bootloader-entry.md#option-b-physical-bootsel-last-resort)

The physical path is the fallback when the installed application fails to start. Both the stock HTML updater and the Open Captain power-on shortcut require working firmware.

You can use the RAM trial through the stock updater without opening the enclosure. Confirm the hardware path on your exact unit before installing a persistent replacement. If the board lacks an identifiable BOOT button, get the model-specific recovery procedure from PaintAudio before changing flash.

## Restore stock after a persistent installation

The persistent `open_captain_10s.uf2` writes the boot and application image to flash. Recovery requires access to `RPI-RP2`, the correct factory UF2, and your configuration backup.

1. Copy any Open Captain pages, recordings, and calibration files you want to keep off `OPENCP`. Retain the original PaintAudio backup separately.
2. Enter `RPI-RP2` using [footswitch 1 + encoder push at power-on](#enter-bootsel-from-open-captain), or use the physical BOOTSEL path. Copy the original **`MIDICaptain10S_FW5.17.1.uf2`** from your factory bundle to the boot drive and let the device reboot.
3. Follow the factory update instructions to restore your matching configuration backup to the factory setup drive. Verify a normal boot, the display, and a known-good MIDI message. [PaintAudio firmware downloads](https://paintaudio.com/pages/surports)

The stock UF2 covers the flash range reserved for `OPENCP`, so it replaces that volume. Firmware recovery and restoring your settings are two separate steps. On the tested pedal, the owner entered BOOTSEL with the Open Captain shortcut and booted stock FW5 after a persistent 0.2.1 install.
