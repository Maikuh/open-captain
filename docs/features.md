# Features

This comparison uses PaintAudio’s ten-switch FW 5.17.1 as the stock reference. See [Compatibility](compatibility.md) for hardware testing status. [PaintAudio FW 5.x downloads and update notes](https://paintaudio.com/pages/surports)

## Performance

| Feature | Open Captain | Stock FW 5.x |
| --- | --- | --- |
| [SuperMode footswitches](supermode.md) | Press, hold, and release actions. Up to 10 cycle steps per switch, with named actions and command sequences. | SuperMode supports the same gesture types, cycling, and sequences. |
| MIDI commands | Program Change, CC, CC toggles, notes, SysEx, System Common, and Real-Time. Supports PC and CC banking. | Supports these command families and PC and CC banking. |
| [MIDI routing and feedback](supermode.md#bidirectional-midi-and-sysex) | Two-way USB and DIN MIDI with configurable thru. Incoming CC can trigger actions and change presets. RGB SysEx sets LED colors. | USB and DIN MIDI, configurable thru, and external CC and SysEx control. |
| USB HID | Keyboard and numeric keypad shortcuts, mouse clicks, media controls, and command delays. Number-row digit tokens need work. | Keyboard, mouse, and media commands. Number-row digits in FW 5.13 and numeric keypad support in FW 5.16. |
| [Tap tempo and RGB rings](supermode.md#tap-tempo) | Tap BPM and scaled CC values. Per-step RGB, selection groups, and a choice of dim or off between tap flashes. | Tap BPM and scaled CC values, with configurable colors and tap and selection LED modes. |
| [MIDI Clock](supermode.md#midi-clock) | Send continuous clock over USB, DIN, or both. Follow a host over USB or DIN for BPM and tap LED timing. | Tap tempo and individual Real-Time commands. Continuous MIDI Clock is unavailable. |
| [Time Engine](supermode.md#start-time-engine-playback-on-a-beat) | Record and play tracks. Start immediately or on the next beat of outgoing or incoming MIDI Clock. | Record and play tracks with preset commands. |
| [Wireless MIDI](gold-radio.md) | Gold and Blue switch between DIN and radio from the rotary menu. USB stays active. | Gold and Blue use a preset setting for wireless routing. |
| [Expression inputs](supermode.md#calibrate-an-expression-pedal) | Two inputs with heel/toe calibration, adjustable or reversed CC ranges, unplugged-input detection, and an optional position meter. | Two expression inputs with configurable CC assignments and ranges, plus an on-screen position indicator. |
| [Display](supermode.md#display-and-expression) | Classic and Amber themes, preset and action labels, program numbers, outgoing MIDI, BPM, and an optional battery icon. | Displays the preset, action, program, transmitted command, BPM, expression, and battery status. |

## Presets and setup

| Feature | Open Captain | Stock FW 5.x |
| --- | --- | --- |
| [Preset navigation](supermode.md#page-picker) | Up to 100 SuperMode slots. Preview names in the rotary picker, recall the last page, and optionally send a CC when a page loads. | Switch pages with preset commands and recall the last used page at boot. |
| [Rotary controls](supermode.md#rotary-menu) | A press opens the settings menu or sends a MIDI toggle. Turning can send a configurable CC during play. | Configurable rotary CC and push toggle in SuperMode. GeekMode uses the knob to edit settings. |
| [USB Setup](supermode.md#usb-setup) | Open the setup drive from the rotary menu or at boot. Eject and hold **E** to reload presets and return to play. | Enter USB Setup by holding **1** at power-on. Configure pages as text files on the setup drive. |
| [Preset Editor](../editor/index.html) | Edit multiple pages, preview the display, pick LED colors, validate with the firmware parser, check page links, and learn MIDI or SysEx. Export a page or a ZIP. | Bundled offline editor for common commands. SysEx, HID, and advanced settings are edited in the page text. |
| [MIDI Monitor](../editor/midi-monitor.html) and [backups](supermode.md#back-up-or-restore-a-setup) | Inspect and send MIDI or SysEx. Test switch gestures, RGB, and tap tempo. Export setup backups and compare a restore before copying files. | Back up the setup drive by copying its files. |
| [Installation and recovery](recovery.md) | Source builds, a persistent UF2, an optional RAM trial, and a rotary-button BOOTSEL shortcut. | Vendor UF2 and HTML updater. |

## Stock modes and charging

| Feature | Open Captain | Stock FW 5.x |
| --- | --- | --- |
| [Kemper Profiler Player](supermode.md#kemper-profiler-player) | Opt-in SuperMode preset for rig names, effect LEDs, and tuner feedback. Hardware verification pending. | Dedicated KPP modes with two-way feedback and tuner. |
| GeekMode and LPSW | Outside the current SuperMode scope. | GeekMode for on-device editing. The factory bundle also includes LPSW files. |
| NiMH charging | Off in the standard build. An optional source build enables the charging trial on equipped hardware. Verification pending. | Configurable from the preset on charging-capable models. |
