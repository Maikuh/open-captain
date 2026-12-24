---
title: Features
---

✅ Supported · 🟡 Partial support · ❌ Unavailable

Stock comparisons use the ten-switch FW 5.17.1. For hardware testing, see [Compatibility](compatibility.md). [PaintAudio FW 5.x release notes](https://paintaudio.com/pages/surports)

## Performance

| Feature | Open Captain | Stock FW 5.x | Notes |
| --- | :---: | :---: | --- |
| [SuperMode footswitches](supermode.md) | ✅ | ✅ | Named press, hold, release, and [double-press](supermode.md#double-press) actions. Assign sequences and cycle through switch states. |
| [Exclusive scene groups](supermode.md#exclusive-scene-groups) | ✅ | ✅ | Select one scene per group and keep stomps independent. |
| MIDI commands | ✅ | ✅ | PC, CC, CC toggles, [CC ramps](supermode.md#cc-ramps), notes, SysEx, System Common, and Real-Time. PC and CC banking. |
| [MIDI routing and feedback](supermode.md#bidirectional-midi-and-sysex) | ✅ | ✅ | Two-way USB and DIN with MIDI thru, incoming CC control, and RGB SysEx feedback. |
| [Per-switch CC and PC feedback](supermode.md#incoming-midi-feedback-for-a-switch) | ✅ | 🟡 | Open Captain maps host messages to switch states and cycle steps. Stock provides fixed external control CCs and RGB SysEx. |
| [Ring animations](supermode.md#ring-animations) | ✅ | 🟡 | Flash or spin a ring per cycle step, at a fixed speed or on the beat. A host can select the state through feedback. Stock blinks on tap tempo. |
| [MIDI panic](supermode.md#midi-panic) | ✅ | 🟡 | Open Captain uses one action to stop Time Engine and clear held notes and sustain across all channels. |
| [USB HID](supermode.md#keyboard-number-keys) | ✅ | ✅ | Keyboard shortcuts, number row, numeric keypad, mouse, and media. |
| [Tap tempo and RGB rings](supermode.md#tap-tempo) | ✅ | ✅ | Tap BPM, scaled CC, and RGB colors. Open Captain can dim or turn off LEDs between flashes. |
| [Continuous MIDI Clock](supermode.md#midi-clock) | ✅ | ❌ | Send clock over USB, DIN, or wireless. Follow a host on its selected input. |
| [Time Engine](supermode.md#start-time-engine-playback-on-a-beat) | ✅ | ✅ | Record and play MIDI tracks. |
| [Beat-synced track start](supermode.md#start-time-engine-playback-on-a-beat) | ✅ | ❌ | Queue playback for the next beat of sent or received clock. |
| [Clock-synced Time Engine loops](supermode.md#loop-a-time-engine-track) | ✅ | ❌ | Record and repeat a MIDI phrase over 1, 2, or 4 bars and follow tempo changes. |
| [Deferred track saves](supermode.md#save-a-take-while-using-midi-clock) | ✅ | ❌ | Hold a completed take in memory while sending clock. |
| [Wireless MIDI](gold-radio.md) | ✅ | ✅ | Gold and Blue select the radio from Open Captain’s rotary menu. A stock `wireless_2.4g` preset setting is accepted but leaves the choice to the menu. |
| [Expression inputs](supermode.md#expression-pickup-curves-and-endpoint-actions) | ✅ | ✅ | Open Captain includes calibration, pickup, response curves, and heel/toe commands. |
| [Display](supermode.md#display-and-expression) | ✅ | ✅ | Preset name, action, program, BPM, and battery status. Open Captain adds themes, [host-supplied labels](supermode.md#host-display-text), [MIDI history](supermode.md#midi-history), and a [background image](supermode.md#background-image). |

## Presets and setup

| Feature | Open Captain | Stock FW 5.x | Notes |
| --- | :---: | :---: | --- |
| [Preset navigation](supermode.md#page-picker) | ✅ | ✅ | Open Captain includes a named page picker and optional page-load CC across 100 slots. |
| [Rotary controls](supermode.md#rotary-menu) | ✅ | ✅ | Configurable rotary CC and push toggle. Open Captain can open its menu with a press. |
| [USB Setup](supermode.md#usb-setup) | ✅ | ✅ | Open Captain also opens USB Setup from the rotary menu. |
| [Preset Editor](/editor/) | ✅ | 🟡 | Open Captain adds multi-page editing, autosave, undo, validation, MIDI Learn, and [applying edits with backup](supermode.md#apply-preset-edits-to-the-pedal). |
| [Preset simulator](supermode.md#simulate-a-preset) | ✅ | ❌ | Preview switch gestures, outgoing MIDI, LEDs, and display in the editor. |
| [Live mode](supermode.md#mirror-the-pedal-in-the-editor) | ✅ | ❌ | See held switches and rings from a connected pedal in the editor, and trigger its switches. |
| [MIDI Monitor](/monitor/) | ✅ | ❌ | Inspect, filter, and export MIDI. Send messages, test gestures and RGB, and measure or generate clock. |
| [Setup backup and restore](supermode.md#back-up-or-restore-a-setup) | ✅ | ✅ | Open Captain adds ZIP backups and restore previews. Stock uses file copies. |
| [Installation and recovery](recovery.md) | ✅ | ✅ | Open Captain offers a persistent UF2, a RAM trial build, and a rotary BOOTSEL shortcut. Stock uses its HTML updater. |

## Stock modes and charging

| Feature | Open Captain | Stock FW 5.x | Notes |
| --- | :---: | :---: | --- |
| [Kemper Profiler Player](supermode.md#kemper-profiler-player) | 🟡 | ✅ | Open Captain uses a SuperMode feedback preset. Hardware testing pending. Stock has dedicated KPP modes. |
| GeekMode | ❌ | ✅ | On-device command editing in stock firmware. |
| NiMH charging | 🟡 | ✅ | Open Captain offers an optional trial build with hardware verification pending. Stock supports charging on equipped models. |
