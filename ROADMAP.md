# Open Captain roadmap

## Charging trial

Verify charging on hardware before enabling it in the standard build.

- [ ] Confirm that the lightning bolt appears when charging starts on Gold and clears when switching to a preset with charging off. Use the [charging trial guide](engineering/firmware-notes.md#charging-trial) with matched rechargeable NiMH cells and record GP26 and GP29 with USB connected when GP29 is in the stock start window. The bolt reports the firmware's GP6 command.
- [ ] Measure charge current and verify that charging stops at the voltage cutoff and when USB power is removed. Run these checks on each charging-capable board revision before enabling charging in the standard build.

In the USB-only check with the battery bay empty, the owner reported GP26 at 5.0 V and GP29 at 0.3 V with `battery_charge` both on and off. The GP29 reading is below the 1.90 V minimum for starting a charge.

## Setup drive

- [ ] On a 10s, write files to the setup drive and cut power during the write several times. Confirm that the drive mounts each time and that every file holds its old or new contents. The host test covers this with simulated power cuts described in the [firmware notes](engineering/firmware-notes.md).

## Controller ports

- [ ] Send a burst of LED RGB SysEx messages and confirm that every ring settles on its last color.
- [ ] Put the USB host to sleep, press switches, wake it, and confirm that no old MIDI messages arrive.
- [ ] Test the [Lite 8, Mini 6, Nano 4, Duo, One, and EXP/SW RAM trials](site/content/docs/docs/recovery.md#run-the-trial) on physical units. Confirm flash layout and recovery before enabling persistent builds.
- [x] Reverse-engineer Lite 8 stock FW5 to map the switches, LEDs, display, flash layout, and recovery path.
- [ ] On a Lite 8, confirm the LED order in each ring and what GP19 powers. The flash is at least 8 MiB, so a persistent build can follow a successful RAM trial.
- [x] Reverse-engineer EXP/SW Captain stock FW1.2 to identify its processor, expression and switch inputs, MIDI, storage, and recovery path.
- [ ] On an EXP/SW unit, record the flash size with `picotool info -a`, the encoder direction, the third LED's role, and what GP21 and GP22 sense.
- [ ] Drive expression calibration from the encoder so EXP/SW can calibrate.

## DIN MIDI input

- [ ] Verify the DMA ring for DIN MIDI receive on hardware: send a numbered CC burst at the DIN input during page changes and a settings save, check for missing values, and confirm the [MIDI diagnostics](site/content/docs/docs/supermode.md#midi-diagnostics) overrun count stays at zero. Repeat on the Gold after switching back from wireless.
