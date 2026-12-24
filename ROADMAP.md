# Open Captain roadmap

## Charging trial

Verify charging on hardware before enabling it in the standard build.

- [ ] Confirm that the lightning bolt appears when charging starts on Gold and clears when switching to a preset with charging off. Use the [charging trial guide](engineering/firmware-notes.md#charging-trial) with matched rechargeable NiMH cells and record GP26 and GP29 with USB connected when GP29 is in the stock start window. The bolt reports the firmware's GP6 command.
- [ ] Measure charge current and verify that charging stops at the voltage cutoff and when USB power is removed. Run these checks on each charging-capable board revision before enabling charging in the standard build.

In the USB-only check with the battery bay empty, the owner reported GP26 at 5.0 V and GP29 at 0.3 V with `battery_charge` both on and off. The GP29 reading is below the 1.90 V minimum for starting a charge.

## Setup drive

- [ ] On a 10s, write files to the setup drive and cut power during the write several times. Confirm that the drive mounts each time and that every file holds its old or new contents. The host test covers this with simulated power cuts described in the [firmware notes](engineering/firmware-notes.md).

## Controller ports

- [ ] Chain two pedals over DIN with `midithrough = [all]` on the second one. Confirm that both see the host's feedback and that a chain closed back into the first pedal does not repeat messages.
- [ ] Send a patch dump of several KB from USB to a DIN device and back with thru on. Press switches during the transfer and confirm that the dump arrives intact and that the switch messages follow it.
- [ ] Check flash and spin [ring animations](site/content/docs/docs/supermode.md#ring-animations), the on-screen [MIDI history](site/content/docs/docs/supermode.md#midi-history), and a [background image](site/content/docs/docs/supermode.md#background-image) on a color display, and compare the longest poll interval in the MIDI diagnostics with each one off and on.
- [ ] Run the Preset Editor's live mode against a pedal for several minutes, and check the identity reply in **Install firmware**.
- [ ] Send a burst of LED RGB SysEx messages and confirm that every ring settles on its last color.
- [ ] Put the USB host to sleep, press switches, wake it, and confirm that no old MIDI messages arrive.
- [ ] Test the [Lite 8, Mini 6, Nano 4, Duo, One, and EXP/SW RAM trials](site/content/docs/docs/recovery.md#run-the-trial) on physical units. Confirm flash layout and recovery before enabling persistent builds.
- [x] Reverse-engineer Lite 8 stock FW5 to map the switches, LEDs, display, flash layout, and recovery path.
- [ ] On a Lite 8, confirm the LED order in each ring and what GP19 powers. The flash is at least 8 MiB, so a persistent build can follow a successful RAM trial.
- [x] Reverse-engineer EXP/SW Captain stock FW1.2 to identify its processor, expression and switch inputs, MIDI, storage, and recovery path.
- [ ] On an EXP/SW unit, record the flash size with `picotool info -a`, the encoder direction, the third LED's role, and what GP21 and GP22 sense.
- [x] Drive expression calibration from the encoder so EXP/SW can calibrate.
- [ ] On an EXP/SW unit, calibrate a pedal on each jack and confirm that the encoder controls match the screen.
- [ ] On a 10s, Lite 8, or Mini 6, probe the EXP jacks before adding footswitch modes: how the reference contact is driven, whether shorting it to the sleeve is safe, whether GP21 and GP22 are jack-detect contacts, and whether presses need ADC thresholds.

## DIN MIDI input

- [ ] Verify the DMA ring for DIN MIDI receive on hardware: send a numbered CC burst at the DIN input during page changes and a settings save, check for missing values, and confirm the [MIDI diagnostics](site/content/docs/docs/supermode.md#midi-diagnostics) overrun count stays at zero. Repeat on the Gold after switching back from wireless.
