# RAM trial and stock recovery

## Try Open Captain without replacing FW5

The **RAM trial** targets RP2040 SRAM and uses a volatile setup disk. The chip can load this image over its BOOTSEL USB interface while keeping the existing flash contents. A complete power cycle discards the trial and boots the installed firmware. [Build the RAM trial from source](https://github.com/Maikuh/open-captain/blob/main/README.md#optional-builds) · [RP2040 datasheet §2.8.4](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf#page=144)

1. While stock FW5 is still installed, hold **1** while powering on to open its configuration drive. Copy the entire drive to your Mac and keep the matching 10-switch factory UF2.
2. Follow the update instructions in the PaintAudio archive to open `RPI-RP2`. The included `MIDICAPTAINBOOT.HTML` uses Chrome or Edge Web Serial to request a bootloader reset. The target is the **`RPI-RP2`** boot drive.
3. Copy **`open_captain_ram_trial.uf2`** to `RPI-RP2`. The boot drive should disappear and the RAM trial should show its setup screen and mount a small `OPENCP` drive.
4. The example page is optional. To test configuration writes, copy it to `OPENCP/supersetup/page0.txt`. Eject `OPENCP` in Finder, then hold **E** for about one second to enter SuperMode. The USB device disconnects and reconnects as a MIDI and HID device. With no page uploaded, the trial loads its built-in pages.
5. Completely power off, then power on normally to return to the installed firmware. With battery or DC power connected, turning off USB alone may leave the pedal powered.

The USB setup drive in the trial is 64 KiB. Upload a page or two for the test. The flash persistence check belongs to the separate flash build. See the [PaintAudio firmware download](https://paintaudio.com/pages/surports).

To try expression calibration in RAM, eject `OPENCP`, then hold **footswitch 2 + encoder push** for about one second. Follow the [expression setup steps](supermode.md#calibrate-an-expression-pedal). A power cycle discards the trial calibration.

## Enter BOOTSEL from Open Captain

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

The persistent `open_captain.uf2` writes the boot and application image to flash. Recovery requires access to `RPI-RP2`, the correct factory UF2, and your configuration backup.

1. Copy any Open Captain pages, recordings, and calibration files you want to keep off `OPENCP`. Retain the original PaintAudio backup separately.
2. Enter `RPI-RP2` using [footswitch 1 + encoder push at power-on](#enter-bootsel-from-open-captain), or use the physical BOOTSEL path. Copy the original **`MIDICaptain10S_FW5.17.1.uf2`** from your factory bundle to the boot drive and let the device reboot.
3. Follow the factory update instructions to restore your matching configuration backup to the factory setup drive. Verify a normal boot, the display, and a known-good MIDI message. [PaintAudio firmware downloads](https://paintaudio.com/pages/surports)

The stock UF2 covers the flash range reserved for `OPENCP`, so it replaces that volume. Firmware recovery and restoring your settings are two separate steps. On the tested pedal, the owner entered BOOTSEL with the Open Captain shortcut and booted stock FW5 after a persistent 0.2.1 install.
