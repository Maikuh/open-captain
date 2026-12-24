---
title: RAM trial and stock recovery
---

## Try Open Captain without replacing FW5

The **RAM trial** runs from RP2040 SRAM and uses a 64 KiB setup drive in memory. A complete power cycle discards the trial and boots the installed firmware. The Mini 6, Nano 4, Duo, and One trials are built from community hardware maps. The Lite 8 and EXP/SW trials are built from the stock FW5.17.2 and FW1.2 images. All still need physical verification. [RP2040 datasheet §2.8.4](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf#page=144)

### Get a RAM trial

[Releases](https://github.com/Maikuh/open-captain/releases) after 0.2.32 include a ready-made `open_captain_<model>_ram_trial.uf2` for every model. Download the file for your device and continue with [Run the trial](#run-the-trial). To try unreleased changes or 0.2.32, build it from source.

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

#### MIDI Captain Lite 8

```sh
cmake -S . -B build-ram-lite8 -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=lite8 \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-lite8 &&
python3 scripts/verify-release-uf2.py --ram build-ram-lite8/firmware/open_captain_lite8_ram_trial.uf2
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

#### MIDI Captain Duo

```sh
cmake -S . -B build-ram-duo -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=duo \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-duo &&
python3 scripts/verify-release-uf2.py --ram build-ram-duo/firmware/open_captain_duo_ram_trial.uf2
```

#### MIDI Captain One

```sh
cmake -S . -B build-ram-one -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=one \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-one &&
python3 scripts/verify-release-uf2.py --ram build-ram-one/firmware/open_captain_one_ram_trial.uf2
```

#### EXP/SW Captain

```sh
cmake -S . -B build-ram-expsw -G Ninja \
  -DCAPTAIN_RP2040=ON -DCAPTAIN_RAM_TRIAL=ON -DCAPTAIN_ENABLE_CHARGE=OFF -DCAPTAIN_DEVICE=expsw \
  -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Release &&
cmake --build build-ram-expsw &&
python3 scripts/verify-release-uf2.py --ram build-ram-expsw/firmware/open_captain_expsw_ram_trial.uf2
```

### Run the trial

#### Open the boot drive on 10s, Lite 8, Mini 6, or Nano 4

1. On stock FW5, hold **1** at power-on to mount the stock setup drive. Back up its entire contents and keep the factory UF2 for your exact model.
2. Open `MIDICAPTAINBOOT.HTML` from the matching PaintAudio FW5 package in desktop Chrome or Edge. Click **BOOT**, select the pedal's serial port, and connect. Wait for **`RPI-RP2`**. [PaintAudio downloads and update instructions](https://paintaudio.com/pages/surports)

#### Open the boot drive on Duo or One

1. On stock, hold **KEY0** while plugging in USB to mount `MIDICAPTAIN`. KEY0 is the lower switch on Duo and the only switch on One. Copy the entire drive, including the license folder, then eject it. Note the original DIP switch positions so you can restore them before returning to stock. [PaintAudio Duo firmware and manual](https://paintaudio.com/products/midi-captain-duo-controller-with-hid-multi-state-cycling-1) · [PaintAudio One firmware and manual](https://paintaudio.com/products/midi-captain-one-controller-with-hid-multi-state-cycling-1)
2. If stock exposes a CircuitPython serial console, connect to it at **115200 baud** and press **Ctrl+C** for the `>>>` prompt. Enter the following lines one at a time. The reset opens **`RPI-RP2`**. If the port or prompt is unavailable, use the [physical BOOTSEL method](#what-independent-bootsel-access-means) for your board. [Community serial and hardware recovery guide](https://github.com/MC-Music-Workshop/midi-captain-max/blob/64c58fced71728423c20baad501078cd7f803ecd/docs/recovery-bootloader-entry.md)

```python
import microcontroller
microcontroller.on_next_reset(microcontroller.RunMode.UF2)
microcontroller.reset()
```

#### Open the boot drive on EXP/SW

Open `MIDICAPTAINBOOT.HTML` from the EXP/SW FW1.2 package in desktop Chrome or Edge. Click **BOOT**, select the **TinyUSB Serial** or **Pico** port, and connect. Wait for **`RPI-RP2`**. Stock keeps its settings in flash, which the RAM trial does not touch.

#### Load and check the RAM trial

1. Copy the verified `*_ram_trial.uf2` for your model to **`RPI-RP2`**. On macOS, drag the file onto the drive in Finder. Wait for **`OPENCP`** to mount. Duo and One show **USb** during setup.
2. For the first run, use the built-in Programs and Effects pages. Eject `OPENCP` in Finder or Explorer, then hold **E** on the 10s, **D** on Lite 8, **B** on Mini 6 and Nano 4, **KEY0** on Duo and One, or the encoder on EXP/SW for about one second. Duo and One show **rdY** after ejecting. The pedal reconnects as a MIDI and HID device.
3. Tap each switch and check its ring and the outgoing MIDI in the [MIDI Monitor](/monitor/). Open the menu with the rotary knob on 10s, Lite 8, and EXP/SW, a hold of **B** on Mini 6 and Nano 4, or a hold of **KEY0** on Duo and One. On EXP/SW, set the [jack modes](#expsw-controls) before plugging in. Use **Page Picker** to try Effects and **USB Setup** to check that the drive mounts again.
4. Save any trial presets you want to keep. Turn off or disconnect **all** power sources, including USB, external DC, and batteries, then power on normally. Confirm that the original firmware and setup return.

On the **10s** and **Lite 8**, eject `OPENCP`, then hold **footswitch 2 + encoder push** for about one second to try [expression calibration](supermode.md#calibrate-an-expression-pedal).

### Lite 8 controls

The Lite 8 has switches **1–4** on top and **A–D** below. It works like the 10s, except that **D** does the job of the 10s's **E**: it goes back in the menu, leaves expression calibration, and returns to play after ejecting `OPENCP`. Select the Lite 8 switch labels in the editor and MIDI Monitor. The 10s presets' `[key5]` and `[keyE]` have no switch on the Lite 8. The LED order within each ring, and the role of GP19, which stock drives high before starting the display, are unconfirmed on hardware.

### Mini 6 and Nano 4 controls

On the built-in pages, hold **B** to open the menu. Tap **1** or **2** to move, **A** to select, and **B** to go back. To keep that shortcut when uploading a custom preset, assign `long1 = [menu]` under `[keyB]` before copying the page to `OPENCP/supersetup/`.

The Mini 6 uses **1–3** and **A–C**. The Nano 4 uses **1–2** and **A–B**. Select those labels in the editor and MIDI Monitor. The trials use the same preset labels and MIDI switch IDs as the 10s for their available switches.

### Duo and One controls

Hold **KEY0** on a built-in page, or flip **DIP 1** in either direction while playing, to open the menu. In the menu, **tap KEY0** to advance, **hold for at least 0.7 seconds and release** to select, or **hold for two seconds or longer and release** to go back. On Duo, **KEY1** also goes back in the menu. Flipping **DIP 1** again closes the menu or picker.

| LCD | Meaning |
| --- | --- |
| **PAG** | Page Picker. In the picker, **P00** is page 0, **P01** is page 1, and so on. |
| **USb** | USB Setup. After ejecting `OPENCP`, **rdY** means hold KEY0 to return to play. |
| **CLo** | MIDI Clock. **SUb**, **Sdn**, and **ALL** send clock over USB, DIN, or both. **FUb** and **Fdn** follow USB or DIN. **OFF** disables clock. |
| **LEd** | Tap LED. **LO** dims the LED between flashes. **OFF** turns it off between flashes. |
| **trC** | Time Engine track start. **InS** starts immediately. **bEt** starts on the next beat. **L-1**, **L-2**, and **L-4** loop for 1, 2, or 4 bars. |
| **UnS** | Unsaved Take, also shown in play while a take is waiting. In this menu, **SAv** saves and **dEL** discards. **CLo** means the pedal is sending clock, so change MIDI Clock to **OFF**, **FUb**, or **Fdn** first. |
| **ArM**, **rEC** | A fixed-length loop recording is armed or recording. |
| **Err**, **bSY** | **Err** is a setup or preset error. **bSY** means a Time Engine track must be stopped, or a take saved or discarded, before USB Setup. |

In play, the LCD shows the current tempo when present, the program number, or the page number. In presets, **KEY0** is `[key1]` and the Duo's **KEY1** is `[key2]`. To keep the hold shortcut in a custom preset, assign `long1 = [menu]` under `[key1]` and put the tap action in `short_up1`. DIP 1 remains available while playing any preset.

### EXP/SW controls

Push the encoder to open the menu. Turn it to move, push and release to select, and hold it for 0.7 seconds to go back. **CH1 Jack** and **CH2 Jack** set each input's mode. The modes are saved with the other menu settings and apply to every page.

| Mode | Use for | Preset keys |
| --- | --- | --- |
| **Switch** (default) | One-button footswitch on the tip | CH1 is `[key1]`, CH2 is `[key3]` |
| **Dual switch** | Two-button footswitch on tip and ring | CH1 is `[key1]` and `[key2]`, CH2 is `[key3]` and `[key4]` |
| **Expression** | Expression pedal with the wiper on the tip | CH1 is EXP1, CH2 is EXP2 |
| **Exp reversed** | Expression pedal with the wiper on the ring | CH1 is EXP1, CH2 is EXP2 |

Choose the mode that matches the plugged pedal. The expression modes drive one contact high. A footswitch plug connects that contact to ground, so set the jack to a switch mode before plugging in a footswitch. The trial sets that output to the RP2040's weakest 2 mA drive strength.

The first two LEDs follow the `[key1]` and `[key3]` colors. To calibrate an expression pedal, set its jack to an expression mode, then open **Exp Calibration** from the menu. Turn the encoder to pick the input, push to start and to capture each position, and hold to go back. Turning on the heel screen offers to clear a saved range. The encoder direction and the role of the third LED are unconfirmed on hardware.

## Enter BOOTSEL from Open Captain

Use this shortcut on the **10s**. On an EXP/SW running the trial, holding the encoder while the trial starts also enters BOOTSEL. The other RAM trials have no BOOTSEL shortcut.

1. Eject `OPENCP` if it is mounted and power the pedal fully off.
2. Hold **footswitch 1** and **press the rotary encoder knob down**. Keep both controls held while powering on.
3. Open Captain briefly shows **BOOTSEL** and **RPI-RP2**, then hands over to the RP2040 boot ROM. The screen may go dark at that point. Release both controls when **`RPI-RP2`** appears in Finder. If `OPENCP` appears, power off and try again with the encoder button pressed before power-on.

Use this shortcut for an Open Captain update or stock rollback. Footswitch **1** by itself opens the configuration drive. After ejecting `OPENCP`, hold **E** to return to SuperMode. PaintAudio's HTML updater uses the stock firmware's USB serial interface.

## Install and back up with picotool

`picotool` is Raspberry Pi's command-line loader. It talks to the RP2040 boot ROM over USB, so it works even when the `RPI-RP2` drive never appears on your computer. It can also save the pedal's entire flash before you install, which makes going back to stock a single command. [picotool](https://github.com/raspberrypi/picotool)

### Set up picotool

- **macOS:** `brew install picotool`.
- **Linux:** install your distribution's `picotool` package. Add its udev rules, or run the commands with `sudo`.
- **Windows:** install the driver once. Put the pedal in BOOTSEL, run [Zadig](https://zadig.akeo.ie), select **RP2 Boot (Interface 1)**, choose **WinUSB**, and click **Install Driver**.

### Load firmware

1. Put the pedal in BOOTSEL. From stock FW5, use the [boot drive steps for your model](#run-the-trial). From Open Captain on a 10s, use [footswitch 1 + encoder push at power-on](#enter-bootsel-from-open-captain). The pedal is ready even if `RPI-RP2` never mounts. Open Captain can't be rebooted into BOOTSEL with `picotool -f`, so always enter it on the pedal.
2. Check that picotool sees the pedal. If it reports that no device in BOOTSEL mode was found, power off and enter BOOTSEL again.

   ```sh
   picotool info -a
   ```

3. Before your first install, save the whole flash. From stock FW5, this captures the factory firmware and its setup drive together. Keep the file with your other backups.

   ```sh
   picotool save -a midi-captain-backup.bin
   ```

4. Load the UF2. `-v` checks the written data and `-x` restarts the pedal into it. A `*_ram_trial.uf2` loads the same way and runs from memory without changing flash.

   ```sh
   picotool load -v -x open_captain_10s.uf2
   ```

### Restore a flash backup

Copy any pages, recordings, and calibration you want to keep off `OPENCP` first. The backup replaces the whole flash, including the setup drive. Restore only a backup taken from the same pedal. Enter BOOTSEL, then run:

```sh
picotool load -v -x midi-captain-backup.bin
```

## Check the first boot after an update

Once the UF2 has copied, let the pedal reboot with its switches and encoder released. Note the page name and any warning on screen before power cycling.

- Hold a performance footswitch. Its segment just beneath the header should light, ordered **1–5**, then **A–E**. This tests local input independently of MIDI. If it lights, try a switch with a known assignment and check the MIDI host for its message.
- **Check setup files** or **Page N line M error** means a preset could not be loaded. The firmware tries other available pages and can run the built-in Programs page. To repair a preset, boot holding **1**, copy the page off `OPENCP`, and run the host checker to find the rejected line.
- **No setup drive** at boot, or **No drive: boot 1+E** on the home screen, means the performance build could not mount its Open Captain setup volume. This is expected after installing stock firmware and returning to Open Captain, because the stock UF2 overwrites `OPENCP`. To create a fresh setup volume, power on holding **1 + E** for two seconds, then copy your pages back. Format only after making a backup, since it erases the setup volume.

If a press segment stays dark, record the page name or setup-screen text and whether it is the automatic reboot straight from `RPI-RP2` or a later cold boot.

## What independent BOOTSEL access means

BOOTSEL is the RP2040's built-in USB loader. Entry is **independent** when it works even if the application stored in flash fails to start. An internal **BOOTSEL** or **BOOT** button on the RP2040 module is the usual method reported for MIDI Captain units. Hold that button while connecting USB to a fully powered-off device and release it once `RPI-RP2` appears. The internal layout of your specific unit has yet to be checked. [Raspberry Pi BOOTSEL documentation](https://www.raspberrypi.com/documentation/microcontrollers/pico-series.html) · [MIDI Captain community hardware recovery guide](https://github.com/MC-Music-Workshop/midi-captain-max/blob/64c58fced71728423c20baad501078cd7f803ecd/docs/recovery-bootloader-entry.md#option-b-physical-bootsel-last-resort)

The physical path is the fallback when the installed application fails to start. Both the stock HTML updater and the Open Captain power-on shortcut require working firmware.

The stock FW5 HTML updater and CircuitPython serial console can both open the boot drive on models that provide them. Confirm the hardware path on your exact unit before installing a persistent replacement.

## Restore stock after a persistent installation

The persistent `open_captain_10s.uf2` writes the boot and application image to flash. Recovery requires access to `RPI-RP2`, the correct factory UF2, and your configuration backup. If you saved a full flash backup with picotool before installing, [restore it](#restore-a-flash-backup) instead.

1. Copy any Open Captain pages, recordings, and calibration files you want to keep off `OPENCP`. Retain the original PaintAudio backup separately.
2. Enter `RPI-RP2` using [footswitch 1 + encoder push at power-on](#enter-bootsel-from-open-captain), or use the physical BOOTSEL path. Copy the original **`MIDICaptain10S_FW5.17.1.uf2`** from your factory bundle to the boot drive and let the device reboot.
3. Follow the factory update instructions to restore your matching configuration backup to the factory setup drive. Verify a normal boot, the display, and a known-good MIDI message. [PaintAudio firmware downloads](https://paintaudio.com/pages/surports)

The stock UF2 covers the flash range reserved for `OPENCP`, so it replaces that volume. Firmware recovery and restoring your settings are two separate steps. On the tested pedal, the owner entered BOOTSEL with the Open Captain shortcut and booted stock FW5 after a persistent 0.2.1 install.
