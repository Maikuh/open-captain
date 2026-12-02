# Open Captain roadmap

## SuperMode bench work

The first RAM trial reached USB Setup and SuperMode on the tested pedal, and stock FW5 booted after power cycling. The owner confirmed that version 0.2.1 corrected the display orientation and that a browser-based MIDI tester received MIDI from the pedal over USB.

On the same pedal, the persistent 0.2.1 build loaded the Stage example after normal power cycles. The owner reported a brief flash before the interface appeared. A cold-boot capture showed a bright band even in 0.2.2. Version 0.2.3 enables panel output after loading the first frame and delays the backlight until scanout settles. The owner confirmed that 0.2.3 starts cleanly on the tested pedal. The owner used footswitch **1 + encoder push** to enter BOOTSEL and confirmed that stock FW5 booted after rollback.

The owner confirmed scene selection, stomp toggling, page switching, host-driven LED feedback, and last-page recall with the real Scene/Stomp rig on 0.2.3.

1. Check the 0.2.4 performance display with the existing Scene/Stomp rig. Compare the Classic and Amber themes and check a Program Change page with the large program readout.
2. Run the current RAM trial on the other ten-switch hardware variant when available. Check display startup, USB Setup and preset loading, all ten switches and RGB rings, and USB MIDI. On either variant, check the encoder, expression inputs, and DIN MIDI with the gear that uses them.
3. Mount the RAM setup drive on macOS and Windows. Copy a SuperMode page, eject, and hold **E** to run it. Check USB MIDI input, HID enumeration after the mode change, and DIN MIDI in both directions.
4. Compare common SuperMode gestures and feedback with FW5.17.1. Test the optional Kemper Player preset on a physical Profiler Player, including rig name, effect LEDs, and tuner.

For 0.2.5, check the first performance boot after UF2 upload, the expression meter across both pedal inputs, and tap tempo alongside the existing tuner hold. Verify DIN and USB MIDI/SysEx forwarding on hardware.

The owner confirmed expression calibration on 0.2.6 and confirmed the 0.2.10 heel jitter fix. On 0.2.12, verify both entries in the rotary menu, a canceled capture, and pressing E to go back. Compare the short on-screen MIDI feedback with the USB MIDI monitor for CC, Program Change, and SysEx. Verify that the BOOTSEL cue appears before the `RPI-RP2` drive mounts and that switch 1 alone still opens USB Setup.

The owner confirmed that the 0.2.13 rotary USB Setup workflow works on the tested pedal. Still check Windows, a second setup session without restarting, and HID enumeration after ejecting.

On 0.2.14, check MIDI Clock output intervals on USB and DIN at 120 BPM and after retapping. Change pages and exercise other MIDI controls while monitoring the clock. Feed clock from a host over USB and from a wired DIN source, then confirm that the displayed BPM follows changes and returns to waiting when the source stops sending. Check mode recall on the persistent build.

On 0.2.16, check one menu move per rotary notch in both directions, including reversing after a single notch. Check **Dim** and **Off** between beats and verify the selection after a power cycle on the persistent build.

## Later

- **Battery charging** is disabled in the trial and default flash build. Confirm power and battery sensing, the GP6 charge-enable line, and cutoff behavior on each applicable board revision before enabling it by default. The battery voltage indicator can be checked separately.
- **Gold 2.4 GHz MIDI** is a link to the separate PaintAudio MIDI Mate. Keep the default on wired MIDI until a Gold unit and MIDI Mate can be tested together.
- **GeekMode and LPSW** are outside the SuperMode scope. The stock archive's LPSW folder contains an `LP6` page with a vendor-specific `LPSWSystemExCH` setting. Its purpose has not been confirmed against a device or public protocol spec.
