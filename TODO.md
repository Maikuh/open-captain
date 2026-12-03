# Open Captain TODO

## Charging trial

- [ ] Confirm that the lightning bolt appears when charging starts on Gold and clears when switching to a preset with charging off. Use the [charging trial](engineering/firmware-notes.md#charging-trial) with matched rechargeable NiMH cells and record GP26 and GP29 with USB connected when GP29 is in the stock start window.
- [ ] Measure charge current and verify that charging stops at the voltage cutoff and when USB power is removed. Run these checks on each charging-capable board revision before enabling charging in the standard build. The bolt reports the firmware's GP6 command.

In the USB-only check with the battery bay empty, the owner reported GP26 at 5.0 V and GP29 at 0.3 V with `battery_charge` both on and off. The GP29 reading is below the 1.90 V minimum for starting a charge.
