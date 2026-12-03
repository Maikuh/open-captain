# Features

✅ Supported · 🟡 Partial support · ❌ Unavailable

Stock comparisons use the ten-switch FW 5.17.1. For hardware testing, see [Compatibility](compatibility.md). [PaintAudio FW 5.x release notes](https://paintaudio.com/pages/surports)

## Performance

| Feature | Open Captain | Stock FW 5.x | Notes |
| --- | :---: | :---: | --- |
| [SuperMode footswitches](supermode.md) | ✅ | ✅ | Named press, hold, and release actions. Assign sequences and cycle through switch states. |
| MIDI commands | ✅ | ✅ | PC, CC, CC toggles, notes, SysEx, System Common, and Real-Time. PC and CC banking. |
| [MIDI routing and feedback](supermode.md#bidirectional-midi-and-sysex) | ✅ | ✅ | Two-way USB and DIN with MIDI thru, incoming CC control, and RGB SysEx feedback. |
| [USB HID](supermode.md#keyboard-number-keys) | ✅ | ✅ | Keyboard shortcuts, number row, numeric keypad, mouse, and media. |
| [Tap tempo and RGB rings](supermode.md#tap-tempo) | ✅ | ✅ | Tap BPM, scaled CC, and RGB colors. Open Captain can dim or turn off LEDs between flashes. |
| [Continuous MIDI Clock](supermode.md#midi-clock) | ✅ | ❌ | Send clock over USB, DIN, or both. Follow a host over USB or DIN. |
| [Time Engine](supermode.md#start-time-engine-playback-on-a-beat) | ✅ | ✅ | Record and play MIDI tracks. |
| [Beat-synced track start](supermode.md#start-time-engine-playback-on-a-beat) | ✅ | ❌ | Queue playback for the next beat of sent or received clock. |
| [Clock-synced Time Engine loops](supermode.md#loop-a-time-engine-track) | ✅ | ❌ | Repeat a recorded MIDI phrase over 1, 2, or 4 bars and follow tempo changes. |
| [Wireless MIDI](gold-radio.md) | ✅ | ✅ | Gold and Blue select the radio via Open Captain’s rotary menu or a stock preset setting. |
| [Expression inputs](supermode.md#calibrate-an-expression-pedal) | ✅ | ✅ | Open Captain includes heel/toe calibration, unplugged-input detection, and an optional position meter. |
| [Display](supermode.md#display-and-expression) | ✅ | ✅ | Preset name, action, program, MIDI feedback, BPM, and battery status. Open Captain adds Classic and Amber themes. |

## Presets and setup

| Feature | Open Captain | Stock FW 5.x | Notes |
| --- | :---: | :---: | --- |
| [Preset navigation](supermode.md#page-picker) | ✅ | ✅ | Open Captain includes a named page picker and optional page-load CC across 100 slots. |
| [Rotary controls](supermode.md#rotary-menu) | ✅ | ✅ | Configurable rotary CC and push toggle. Open Captain can open its menu with a press. |
| [USB Setup](supermode.md#usb-setup) | ✅ | ✅ | Open Captain also opens USB Setup from the rotary menu. |
| [Preset Editor](../editor/index.html) | ✅ | 🟡 | Open Captain adds multi-page editing, validation, MIDI Learn, and [applying edits with a backup and preview](supermode.md#apply-preset-edits-to-the-pedal). The stock editor leaves SysEx and HID to page text. |
| [MIDI Monitor](../editor/midi-monitor.html) | ✅ | ❌ | Inspect and send MIDI or SysEx. Test switch gestures, RGB, and tap tempo. |
| [Setup backup and restore](supermode.md#back-up-or-restore-a-setup) | ✅ | ✅ | Open Captain adds ZIP backups and restore previews. Stock uses file copies. |
| [Installation and recovery](recovery.md) | ✅ | ✅ | Open Captain offers a persistent UF2, a RAM trial build, and a rotary BOOTSEL shortcut. Stock uses its HTML updater. |

## Stock modes and charging

| Feature | Open Captain | Stock FW 5.x | Notes |
| --- | :---: | :---: | --- |
| [Kemper Profiler Player](supermode.md#kemper-profiler-player) | 🟡 | ✅ | Open Captain uses a SuperMode feedback preset. Hardware testing pending. Stock has dedicated KPP modes. |
| GeekMode | ❌ | ✅ | On-device command editing in stock firmware. |
| NiMH charging | 🟡 | ✅ | Open Captain offers an optional trial build with hardware verification pending. Stock supports charging on equipped models. |
