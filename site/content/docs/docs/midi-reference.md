---
title: MIDI quick reference
---

Use these messages to control Open Captain from a DAW, foot controller, or your own MIDI software. Send to the Captain’s MIDI input over USB or the active DIN connection. On a 10s Gold or Blue with [Wireless MIDI](gold-radio.md) enabled, the radio takes the place of DIN.

| I want to… | Send |
| --- | --- |
| Set a switch’s RGB color or turn its ring off | [RGB SysEx](#rgb-sysex) |
| Show a stomp or scene’s current state | [Per-switch CC or Program Change feedback](#switch-state-feedback) |
| Run a switch action, load a page, or control a track | [External control CC](#external-control-cc) |
| Send a song or scene name to the screen | [Display text CCs](#display-text) |
| Read MIDI drop and overrun counters | [Diagnostics SysEx](#diagnostics-sysex) over USB |

For a first test, boot into SuperMode, connect over USB, and select the Captain under **Send to** in the [MIDI Monitor](/monitor/). Use **Switch LED test** or paste a complete message into **SysEx (hex)**. Enable **Include SysEx** for either option. Channel numbers, CC numbers, and values in the tables are decimal. Raw MIDI bytes are hexadecimal.

## Enable external control

Add these settings under `[GlobalSetup]` on each page you want to control with RGB SysEx or the fixed CC commands. Fixed CCs use the configured channel, which defaults to 16. RGB SysEx has no MIDI channel.

```text
[GlobalSetup]
externalmidicontrol = [on]
externalmidicontrolch = [16]
```

## Switch numbers

Smaller models keep the same numbers for their available switches. **KEY0** on Duo and One is `[key1]`. **KEY1** on Duo is `[key2]`. On EXP/SW, the CH1 jack is switch 1 (tip) and 2 (ring), and CH2 is 3 and 4.

| Switch | RGB SysEx ID (hex) | Gesture CC | Cycle-step CC | Models |
| --- | --- | --- | --- | --- |
| 1 | `01` | 1 | 21 | All |
| 2 | `02` | 2 | 22 | 10s, Lite 8, Mini 6, Nano 4, Duo, EXP/SW |
| 3 | `03` | 3 | 23 | 10s, Lite 8, Mini 6, EXP/SW |
| 4 | `04` | 4 | 24 | 10s, Lite 8, EXP/SW |
| 5 / UP | `05` | 5 | 25 | 10s |
| A | `06` | 6 | 26 | 10s, Lite 8, Mini 6, Nano 4 |
| B | `07` | 7 | 27 | 10s, Lite 8, Mini 6, Nano 4 |
| C | `08` | 8 | 28 | 10s, Lite 8, Mini 6 |
| D | `09` | 9 | 29 | 10s, Lite 8 |
| E / DOWN | `0A` | 10 | 30 | 10s |

## RGB SysEx

Send 15 bytes. `00 04 10` is the PaintAudio manufacturer ID. The switch byte is followed by one red, green, blue triplet per LED. Each component is `00`–`7F`. To convert an 8-bit RGB component, divide by two and round down. Repeat the triplet for a uniform ring color or set any triplet to `00 00 00` to turn off that LED.

```text
F0 00 04 10 <switch> <R1 G1 B1> <R2 G2 B2> <R3 G3 B3> F7
```

| Result | Complete message (hex) |
| --- | --- |
| Switch 1 red | `F0 00 04 10 01 7F 00 00 7F 00 00 7F 00 00 F7` |
| Switch 1 off | `F0 00 04 10 01 00 00 00 00 00 00 00 00 00 F7` |
| Switch E amber (`#FFA000`) | `F0 00 04 10 0A 7F 50 00 7F 50 00 7F 50 00 F7` |
| Switch E with red, green, and blue LEDs | `F0 00 04 10 0A 7F 00 00 00 7F 00 00 00 7F F7` |

The page’s `ledbright` setting scales the result. The override clears when a page loads or an action or matching feedback updates that switch’s LED state. With [`ledcontrol = [host]`](supermode.md#let-the-host-own-a-ring), actions keep the override. A host can use [Page load CC](supermode.md#page-picker) to know when to resend colors.

## External control CC

Send on `externalmidicontrolch`. The raw CC status byte is `B0` on channel 1 and `BF` on channel 16. The examples use channel 16.

| CC | Value | Effect | Example (hex) |
| --- | --- | --- | --- |
| 1–10 | 1 | Run press action (`short_dw`) | `BF 01 01` presses switch 1 |
| 1–10 | 2 | Run hold action (`long`) | `BF 01 02` runs switch 1’s hold action |
| 1–10 | 3 | Run short-release action (`short_up`) | `BF 01 03` runs switch 1’s short-release action |
| 1–10 | 4 | Run long-release action (`long_up`) | `BF 01 04` runs switch 1’s long-release action |
| 1–10 | 5 | Run double-press action (`double`) | `BF 01 05` runs switch 1’s double-press action |
| 16 | 127 | Play the selected Time Engine track | `BF 10 7F` |
| 17 | 127 | Stop the Time Engine | `BF 11 7F` |
| 18 | 127 | Start a Time Engine recording | `BF 12 7F` |
| 19 | 1–99 | Select an existing track by number | `BF 13 01` selects track 1 |
| 20 | 0–99 | Load an existing `pageN.txt` by its slot | `BF 14 00` loads `page0.txt` |
| 21–30 | 1–10 | Set a switch’s next cycle step and update its LED | `BF 15 02` sets switch 1 to step 2 and uses `ledcolor1` |

To load pages with one CC number each instead of CC20's value, set [`page_select_cc`](supermode.md#load-a-page-from-the-host).

Each gesture value runs its assigned action directly. The cycle-step CC updates the switch without running its action and requires the step to exist in that switch’s `keytimes` cycle. It uses `ledcolor0` for value `1`, `ledcolor1` for value `2`, and so on.

## Switch state feedback

Set a mapping under the switch’s preset section or use **Incoming MIDI feedback** in the editor. Feedback updates LEDs and cycle state without running switch actions. The map’s channel is independent of `externalmidicontrolch`. If a CC matches a feedback mapping and a fixed external control command, feedback takes precedence.

| Map | Example preset setting | What the host sends |
| --- | --- | --- |
| Stomp on/off | `feedback = [CC][1][27][0][127]` | `B0 1B 7F` for the first cycle color, `B0 1B 00` for the idle color |
| Scene selection | `feedback = [PC][1][0]` | `C0 00` to select. Other programs on channel 1 deselect it. |
| CC by cycle step | `feedback = [CCSteps][1][27][0][64][127]` | `B0 1B 40` shows step 2 and makes the next press run step 3. |
| Program Change by cycle step | `feedback = [PCSteps][1][0][-][2]` | `C0 02` shows step 3 and makes the next press wrap to step 1 in a three-step cycle. |

Add `feedback2` through `feedback4` to combine several on/off messages on one switch. Source N shows `ledcolorN`, and the highest-numbered source that is on wins.

For a simple green/off test, add this to the switch 1 section, then send the stomp messages above. See [feedback and scene groups](supermode.md#incoming-midi-feedback-for-a-switch) for setting up multi-step switches and exclusive scenes.

```text
[key1]
ledmode = [normal]
ledcolor0 = [0x000000]
ledcolor1 = [0x00FF00]
feedback = [CC][1][27][0][127]
```

## Display text

On models with a color screen, set `display_text_ch = [1]` under `[GlobalSetup]` to receive text on channel 1. Send these CCs on that channel in order. The display accepts up to 31 printable ASCII characters (`20`–`7E` hex). Begin and commit with no characters to clear the label.

| Step | CC and value (decimal) | Example for `A` (hex) |
| --- | --- | --- |
| Select NRPN | CC99 = 79, CC98 = 67 | `B0 63 4F B0 62 43` |
| Begin | CC6 = 2 | `B0 06 02` |
| Send each character | CC6 = ASCII code | `B0 06 41` |
| Commit | CC6 = 1 | `B0 06 01` |
| Deselect | CC99 = 127, CC98 = 127 | `B0 63 7F B0 62 7F` |

## Diagnostics SysEx

Send `F0 7D 4F 43 01 F7` over USB. The reply on USB is 36 bytes and starts with `F0 7D 4F 43 02`. Six counters follow in this order, then `F7` ends the message.

| Counter | Meaning |
| --- | --- |
| 1 | USB output messages dropped |
| 2 | DIN or wireless output messages dropped |
| 3 | UART receive overrun events, counting a full UART FIFO or a lapped DMA receive ring |
| 4 | Longest interval between performance-loop polls, in microseconds |
| 5 | Switch commands dropped because 63 were already waiting, since the last USB Setup |
| 6 | Long SysEx messages cut short in MIDI thru, plus messages lost while one passed through, since the last USB Setup |

Each counter is an unsigned 32-bit value encoded in five 7-bit bytes, least significant group first. For example, `01 01 00 00 00` decodes to 129. The other counters accumulate from power-on. Firmware up to 0.2.32 replies with 26 bytes and omits counters 5 and 6, and 0.2.33 replies with 31 bytes and omits counter 6. The MIDI Monitor’s **Open Captain MIDI diagnostics** option decodes the reply.

## Identity SysEx

Send `F0 7D 4F 43 06 F7` over USB to ask which firmware is running. The reply is `F0 7D 4F 43 07 <text> F7`, where the ASCII text holds the model, version, and `installed` or `RAM trial`, separated by semicolons. Versions up to 0.2.33 do not reply.

## Live state SysEx

The Preset Editor's [live mode](supermode.md#mirror-the-pedal-in-the-editor) uses these messages over USB. Send `F0 7D 4F 43 03 01 F7` to subscribe and repeat it at least every five seconds, or `F0 7D 4F 43 03 00 F7` to stop. The pedal sends the full state on subscribing, then only what changes, at most every 20 ms.

| Report | Message (hex) |
| --- | --- |
| State | `F0 7D 4F 43 04 <page> <held 1–7> <held 8–10> <control channel> <brightness> F7`. Held switches are bits, lowest first. The channel is 0 when the page has external control off. |
| Ring | `F0 7D 4F 43 05 <switch> <R1 G1 B1> <R2 G2 B2> <R3 G3 B3> F7`, with switch and color bytes as in [RGB SysEx](#rgb-sysex). Colors already include the page brightness. |

## Kemper Player feedback

On pages with `kemper_player = [on]`, the [Kemper Player integration](supermode.md#kemper-profiler-player) accepts CC32 for bank and Program Change for rig selection on the channels the page sends Program Changes on, or on any channel when the page sends none. In the Player SysEx messages below, `a` and `b` can be any 7-bit values. `hi` and `lo` form a 14-bit value with the high seven bits first.

| Feedback | Accepted SysEx (hex) |
| --- | --- |
| Connection sense | `F0 00 20 33 a b 7E 00 7F F7` |
| Rig name | `F0 00 20 33 a b 03 00 00 01 <name bytes> 00 F7` |
| Tuner on/off | `F0 00 20 33 a b 01 00 7F 7E hi lo F7` (1 turns it on) |
| Tuner note | `F0 00 20 33 a b 01 00 7D 54 hi lo F7` |
| Tuner pitch | `F0 00 20 33 a b 01 00 7C 0F hi lo F7` (8192 is centered) |
| Effect state | `F0 00 20 33 a b 01 00 <effect> 03 hi lo F7` (0 is off). Effect IDs are `32`, `33`, `34`, `35`, `38`, `3A`, `3C`, `3D`. |

## Other incoming MIDI

- [Expression pickup](supermode.md#expression-pickup-curves-and-endpoint-actions) uses the latest available value for its configured CC and channel.
- [MIDI Clock Follow](supermode.md#midi-clock) listens for Timing Clock (`F8`) and transport Start (`FA`), Continue (`FB`), and Stop (`FC`) on the selected input.
- With `midithrough = [on]` or `[all]`, unhandled messages can pass between USB and the active DIN or wireless port. This includes Universal Identity Requests, which Open Captain can route to another device. SysEx of any length passes through. Open Captain itself acts on messages up to 64 bytes.
