# FW5.17.1 firmware notes

Open Captain targets SuperMode on the ten-switch RP2040 board. The same flash image targets Gold, Blue, and STD. The RAM trial lets you check a unit before installing the flash image.

## What has been checked

| Area | Checked offline | Bench work |
| --- | --- | --- |
| SuperMode | All 29 factory SuperMode pages and six example files parse. Controller tests cover switch events, MIDI feedback, tap tempo, and page picker preview, cancel, and load. | Scene selection, stomp toggling, page changes, and host-driven LED feedback passed in the owner’s real rig on 0.2.3. Check the 0.2.7 picker and its page-load notifications on hardware. |
| Display | Simulated panel writes verify first-frame blanking, panel-on timing, the backlight ramp, palettes, expression, BPM, and switch and setup status. | The owner confirmed the 0.2.1 rotation fix on the tested pedal. A slow-motion capture showed a brief bright band across the upper display on 0.2.2. The owner confirmed that 0.2.3 starts cleanly on the tested pedal. Check the new display on the next update. |
| USB setup | The host test exercises the actual RAM-backed FAT volume, including creation, upload, remount, page history, and track handling. | The persistent 0.2.1 build loaded the Stage page after normal power cycles on the tested pedal. The owner confirmed last-page recall with the two-page Scene/Stomp rig on 0.2.3. Broader host compatibility remains open. |
| Expression | Tests cover calibration, reversed CC, persistence across FAT remounts, input detection under a modeled disturbance during a switch press, and a resting pedal with slow ADC recovery after a jack probe. | The owner confirmed calibration on 0.2.6 and the heel jitter fix on 0.2.10. Check menu entry, saving, and cancellation on 0.2.11. |
| USB and wired MIDI | USB MIDI framing, running status, local feedback, and USB-to-DIN and DIN-to-USB CC and SysEx forwarding pass host tests. The firmware includes keyboard, mouse, and consumer HID. | The owner confirmed USB MIDI output using a browser MIDI tester during the RAM trial. The 0.2.3 Scene/Stomp rig confirmed USB MIDI output and incoming RGB feedback. Check DIN, HID, and additional MIDI input behavior on hardware. |
| Kemper Player preset | The parser enables Player packets only for opted-in pages. Host tests cover rig name feedback, effect state and tuner packet handling. | Check the example with a physical Profiler Player and verify tuner calibration. |
| Time Engine | Runs in SuperMode and supports recordings with resolved MIDI data. The storage test covers the factory end marker and round-trips MIDI and SysEx. | Compare imported, populated factory tracks with the OEM playback. |
| Optional hardware | The shared flash image starts wired and supports live radio switching. The RAM trial uses wired MIDI. Both default images keep charging disabled. | The owner reported wireless working with the 0.2.18 Gold trial and a MIDI Mate on FW 2.0. The unified 0.2.19 image still needs a [hardware check](../docs/gold-radio.md). |

The flash build uses a 512 KiB setup volume. The RAM trial uses a 64 KiB volatile drive and a smaller Time Engine playback buffer. A full power cycle returns control to the firmware installed in flash. See the [RAM trial and stock recovery guide](../docs/recovery.md).

### MIDI load bench check

Use a Gold, a bidirectional USB MIDI host, a timestamped DIN capture, and a paired MIDI Mate for the wireless run. Record the firmware build and device variant. Disable software MIDI echoes while checking the pedal's MIDI thru.

1. Boot the pedal and snapshot [MIDI diagnostics](../docs/supermode.md#midi-diagnostics) over USB. Send a numbered CC burst at the DIN input while changing pages and sweeping expression. Capture the forwarded USB messages and check for missing or reordered values. Send a separate burst of USB feedback and check that the rings settle on the last host state.
2. In **Send USB + DIN**, capture clock at 120 BPM during the same workload and during a Time Engine loop. Repeat while saving a global setting to exercise flash writes. Record pulse count and min, max, and 99th-percentile inter-pulse intervals against the 20.833 ms nominal interval. Power-cycle before a new run if you need a fresh poll-gap maximum.
3. Saturate USB-to-DIN thru with CC traffic, then trigger a note release and panic from the pedal. Check that the capture contains the release plus CC64 and CC123 on all 16 channels. Compare diagnostic counters before and after. The UART overrun count records observed hardware events, which can cover more than one lost byte.
4. On the Gold, enable wireless and repeat the clock check on the MIDI Mate. Verify **Send USB + Wireless** and **Follow Wireless**, then switch back to DIN while following a host. Check that the pedal waits for the new input and reacquires tempo. Watch for stale ticks when the radio changes routes.

## Firmware evidence

The reference was `MIDICaptain10S_FW5.17.1.uf2` from the PaintAudio 10-switch bundle. Its SHA-256 was `3e5c68df5e9c56eb66861132cbc9e10625a5558f4d4d4b500baf037d41ec2d47`.

- REA 7.0.0 verified 5,505 RP2040 UF2 blocks, family `0xe48bff56`, and extracted the contiguous flash range `0x10000000–0x101580ff` with SHA-256 `883f9a1c6e6dadac3a6f3bef38702a064fd08c664471147467976f03834bd0b3`.
- REA decoded the two Cortex-M0+ vector tables at `0x10000100` and `0x10003000`, with resets at `0x100001e2` and `0x100030e2`. Startup literals and the serial and TinyUSB diagnostic strings indicate a native Arduino-Pico 4.5.4 / C++ build. Open Captain uses the Pico C SDK and independent C source.
- REA's Kuna adapter rejected headerless images. Kuna 1.1011 handled the REA-extracted bytes directly using its raw Thumb/Cortex target, the observed flash base, and the verified reset entries. Binary data remained outside the source tree.
- The native parser at `0x1001f710` reads paired CC number and group width entries. A PC path near `0x1002eb12` bounds extended program values by `128 × PC_Bank_Select` and invokes configured CC messages when crossing a 128-program bank. The factory command specification and manual supplied the published syntax. [PaintAudio downloads](https://paintaudio.com/pages/surports) · [PaintAudio FW5 manual](https://device.report/manual/21025409)
- Time Engine format strings at `0x1005f5bf` and `0x1005f5e0` and the parser at `0x10025e7c` identify record fields, key-action names, numeric MIDI commands and the end marker. The one nonempty factory track contains only the end-marker row.
- Native startup at `0x10042e98` initializes the switch GPIOs and sets UART pins to GP16/17. The radio setup at `0x10042dd4` uses GP4/5, 9,600 baud for setup, 31,250 for MIDI, and a checksum over the first 17 bytes of the module frame. Battery monitoring at `0x10009468` reads GP26 and GP29 and sets GP6. The known STD10 display, LED and connector mappings were checked against public hardware references. [MIDI Captain MAX STD10 map](https://github.com/MC-Music-Workshop/midi-captain-max/blob/64c58fced71728423c20baad501078cd7f803ecd/firmware/dev/devices/std10.py) · [PySwitch STD10 map](https://github.com/goorguer/PySwitch/blob/817fa2dbe6afb369ffbbd5aaf34d059d067d7446/content/lib/pyswitch/hardware/devices/pa_midicaptain_10.py)
- The stock SuperMode parser at `0x10026648` reads `WIRELESS_2.4G` into the route flag used by the GPIO 4 writer at `0x100038b4`. The radio setup sends its frame without waiting for a reply. The inspected path supplied no hardware detection signal, so Open Captain starts wired and takes the route choice from the menu.
- The Kemper implementation follows the observed public Player packet definitions. The tuner display converts the reported center value to an approximate ±50-cent scale. [Kemper MIDI parameter documentation](https://cdck-file-uploads-europe1.s3.dualstack.eu-west-1.amazonaws.com/flex017/uploads/electraone/original/2X/5/554852d1a4f562c1745150d36dcf83ce4402fe88.pdf) · [PySwitch Player protocol reference](https://github.com/goorguer/PySwitch/blob/817fa2dbe6afb369ffbbd5aaf34d059d067d7446/content/lib/pyswitch/clients/kemper/__init__.py)

The firmware was written from the observed interfaces and public protocol references. The source tree contains original code, an original example page, and the attributed FatFs dependency.

## Charging investigation

The ten-switch FW5 manual lists two AA cells and a nominal 250 mA charging current. Use matched rechargeable NiMH cells for any charging trial. Alkaline cells are for powering the pedal with charging off. Voltage alone cannot identify the cells. All 29 factory SuperMode pages in FW5.17.1 have `BATTERY_CHARGE = [off]`. [PaintAudio FW5 manual](https://device.report/manual/21025409)

Static analysis of the stock image found two battery routines at `0x10009468` and `0x10009684`. Both read GP26 for supply sense, GP29 for battery sense, and GP6 for charge enable. They convert each Arduino ADC reading using `3.3 × 3 / 1024`. The boot routine writes GP6 low at `0x1004305a`.

| GP6 state | Behavior observed in stock FW5.17.1 |
| --- | --- |
| Low | Can go high when the page enables charging, supply sense is at least 4.0 V, and battery sense is at least 1.90 V and below 2.80 V. A drop greater than 0.20 V from the prior sample skips that check. |
| High | The active branch writes GP6 low above 3.05 V battery sense. This branch reads only battery sense for the cutoff. |

These are software comparisons on estimated voltages. The voltage indicator reports the sense reading, which can also appear with an empty bay under external power.

On the owner's Gold, the 0.2.20 trial displayed 3.1 V with USB connected and 2.4 V on battery power alone with the same cells. The owner reported a corresponding change in the stock FW5 battery indicator. The start rule uses GP29 with external power present. The observation leaves open how GP29 is coupled to external power and what voltage is present at the battery contacts. Actual charging under those conditions is still unconfirmed.

### Charging trial

Use the [standard 10s flash build flags](../README.md#build-from-source) with `-B build-charging -DCAPTAIN_ENABLE_CHARGE=ON`. The output is `build-charging/firmware/open_captain_10s_charge_trial.uf2`. Charging is off in the default flash and RAM builds.

The trial uses stock's per-page `battery_charge` switch, start window, sudden-drop check, and upper cutoff. It also deasserts the output when supply sense drops below 4.0 V, battery sense drops below 1.90 V, the page turns charging off, or the pedal enters USB Setup or expression calibration.

1. Keep a setup backup. With the pedal powered off, fit a matching pair of rechargeable NiMH AA cells. Use the same external power source that worked with stock on this unit.
2. Enter [BOOTSEL](../docs/recovery.md#enter-bootsel-from-open-captain) and copy `open_captain_10s_charge_trial.uf2` to `RPI-RP2`.
3. In USB Setup, copy the [Charge test preset](../examples/charging/page0.txt) to a free `OPENCP/supersetup/pageN.txt` slot. Eject the drive and hold **E**. Use **Page Picker** to open **Charge test**.
4. Watch the battery icon in the lower left. A lightning bolt indicates that the firmware has enabled GP6. A GP29 estimate of 3.1 V exceeds stock's 2.8 V start threshold. Switch to a preset with `battery_charge = [off]` after checking and verify that the bolt clears if it was shown.

`display_battery` controls the idle icon independently of `battery_charge`. The icon fill maps the GP29 estimate from 2.0 V to 3.0 V. The bolt redraws when GP6 changes, including at the same fill width. Set `debug_power = [on]` in `[GlobalSetup]` or check **Power readings (debug)** in the editor to show both voltage estimates. Compare the readings with USB connected and on battery power alone.

Stock's display routine derives its fill from the GP29 reading in 40 mV steps starting at 2.0 V. It skips drawing at `0x10009576` if the width matches the previous width. The color check at `0x1000957a` runs after that branch and uses orange when GP6 is high, so a charging transition can leave the previous color visible.

The controller tests check the voltage boundaries, sudden-drop behavior, cutoff, and stopping when power or permission is lost. Checking charge current requires a separate electrical measurement.

## Mini 6 and Nano 4 board maps

The RAM trials use the switch GPIO maps from MAX and the matching PySwitch definitions. The LED chain is on GP7 with three pixels per switch and the bottom row's two side pixels swapped. The trials reuse the 240 × 240 ST7789 driver and the GP16/17 MIDI UART. The compact targets initialize the switch inputs, LEDs, display, and UART. The 10s encoder, ADC, and power-control pins are omitted from compact initialization. Hardware and stock recovery verification are still pending. [MAX board maps](https://github.com/MC-Music-Workshop/midi-captain-max/tree/64c58fced71728423c20baad501078cd7f803ecd/firmware/dev/devices) · [PySwitch board maps](https://github.com/Tunetown/PySwitch/tree/955fdd076a51ecf01eb8a15c917b20fe2c915a97/content/lib/pyswitch/hardware/devices)

## Duo and One board maps

KEY0 is GP11 on both targets. The Duo also uses GP9 for KEY1. The GP7 pixel chain starts with the KEY0 ring. DIP 1 uses GP0 on Duo and GP2 on One. The 3-digit LCD uses UART1 at 9600 baud on GP4/5. Its frame is `A5 <left segments> <middle segments> <right segments> 5A`, transmitted three times at 40 ms intervals. Wired MIDI uses UART0 on GP16/17. The C display driver and DIP menu control use the published board maps. Physical RAM trial and bootloader entry still need verification. [MAX hardware reference](https://github.com/MC-Music-Workshop/midi-captain-max/blob/64c58fced71728423c20baad501078cd7f803ecd/docs/hardware-reference.md#duo2-2-switch)

## Verify locally

Run the host tests from the README. To check the factory pages, set `factory` to the `MIDICAPTAIN 10S FS文件` folder in the extracted bundle.

```sh
./build-host/captain_check "$factory/supersetup/"*.txt examples/*/page0.txt
picotool info -a build-ram-10s/firmware/open_captain_10s_ram_trial.uf2
picotool info -a build-rp2040/firmware/open_captain_10s.uf2
```

The RAM trial does not include the flash storage driver. The persistent build links from `0x10000000` and includes the Pico SDK boot stage. It bounds setup-drive access to flash offsets `0x080000–0x0fffff` and refuses access if the executable overlaps the volume. The matching stock UF2 covers the setup-drive range, so save those pages separately before rolling back.

## Verified 0.2.23 images

Host tests passed with and without sanitizers. A simulated panel showed the bolt appearing and clearing at the same voltage and checked the footer with a long preset name, expression meter, RF indicator, and setup warning. Offline Chrome checked the editor controls and preset import, validation, and export. The three images passed the Pico SDK cross-build. Both flash images end before the setup volume and the RAM trial targets SRAM.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001bbff`, 444 blocks | `6c3dc4c621620a9d2fdd6ccd354722622d344307f975e6f5ba053fafb408dd23` |
| `open_captain.uf2` | `0x10000000–0x1001c7ff`, 456 blocks | `3f4fc6a3425631a4b983421109808623d2be3666130cddf19ca4655b4ccd432b` |
| `open_captain_charge_trial.uf2` | `0x10000000–0x1001c8ff`, 457 blocks | `1414ce6aa0bbba05ba2e56858b619f6d0a246af2a10f37ed3f65c86ad5241cb8` |

## Verified 0.2.22 images

Host tests passed with and without sanitizers. A simulated panel verified partial fill at 2.4 V, full fill at 3.1 V, and a visible bolt over the fill while the charger output is enabled. The three images passed the Pico SDK cross-build. Both flash images end before the setup volume and the RAM trial targets SRAM.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001baff`, 443 blocks | `7017764f6f26f7ff51eb0580b0d02a8b8aff687f8e434ce34f9d8028868b104e` |
| `open_captain.uf2` | `0x10000000–0x1001c6ff`, 455 blocks | `d0ae0391f91b37b5227aeb27d4666121eb5e50e86f2f5155a8e052db0e5e8423` |
| `open_captain_charge_trial.uf2` | `0x10000000–0x1001c7ff`, 456 blocks | `14fc6a441241a55567fd343d10cca8bcaddb5ad190865c51e80946d29e78eba6` |

## Verified 0.2.21 images

Host tests passed with and without sanitizers. A simulated panel verified the idle icon, the lightning bolt when the output is enabled, and space for the RF indicator. The three images passed the Pico SDK cross-build. Both flash images end before the setup volume and the RAM trial targets SRAM.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001baff`, 443 blocks | `23198948eeda6ce09752372bcd23cbbf5200ccbdbb3582b6f39aa1da901def5f` |
| `open_captain.uf2` | `0x10000000–0x1001c6ff`, 455 blocks | `2492ab93ebf284a740749edfae46436c8b758980991c5ea1035a9f7aaf1257b9` |
| `open_captain_charge_trial.uf2` | `0x10000000–0x1001c7ff`, 456 blocks | `3f8746491c1045935b777303b923e86cc8d8ae54c42cf751bb38817475dd75c6` |

## Verified 0.2.20 images

The three images passed the Pico SDK 2.2.0 cross-build. Both flash images end before the setup volume. The RAM image only targets SRAM and has no linked flash erase or program functions. Only the charging trial links the charging policy.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001b8ff`, 441 blocks | `609ba56580b05a19a6a01e9d13255f77e03a40c3a667f32e809cda2cfb0221df` |
| `open_captain.uf2` | `0x10000000–0x1001c4ff`, 453 blocks | `b259c4f96e76cf77adea9cf698bb0dbaa417140f85a0af79eb5233395fef77d2` |
| `open_captain_charge_trial.uf2` | `0x10000000–0x1001c5ff`, 454 blocks | `1886eea79b2140c556f09f731a0ee1c823405e1130283e7e51768e3c7ee87009` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. A GPIO and ADC simulation verified charging opt-in and shutoff, including with the build option disabled. A display simulation checked the charge badge alongside RF and the battery estimate. Charging on hardware remains to be checked.

## Verified 0.2.19 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.19. The shared flash UF2 ends before the setup volume. The RAM trial only targets SRAM and has no linked flash erase or program functions.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001b7ff`, 440 blocks | `d5abf52a30497273340c58f452d1d60d55a2a29bdeb7935e9e2e1f5d78b393e9` |
| `open_captain.uf2` | `0x10000000–0x1001c3ff`, 452 blocks | `0310eeff50ce572bffc1700c55322f87122aa7368fb38107db3f2d4a05cab7b3` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. The controller started wired with an imported `WIRELESS_2.4G = [on]` preset and switched routes through the menu. A UART simulation checked wired startup, radio configuration and routing back to DIN. A panel simulation checked the Gold/Blue label, session-only setting and RF indicator. Physical testing of 0.2.19 remains open.

## Verified 0.2.18 images

All three images passed the Pico SDK 2.2.0 cross-build. The radio image was identified as **Open Captain Gold Radio Trial** by Picotool. Both flash images end before the setup volume. The RAM trial only targets SRAM.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001b7ff`, 440 blocks | `6eea4a04327349d37c7698d5a335893ab6c60aef43d44f105e85532b2bfa67e2` |
| `open_captain.uf2` | `0x10000000–0x1001bfff`, 448 blocks | `0c0d9426881c0eba5a9ffe038227e158d9c53c00705c0cbc919b8772c8dc2cc2` |
| `open_captain_gold_radio.uf2` | `0x10000000–0x1001c3ff`, 452 blocks | `05b38bc58e77a0526b2fcd5f67f31471ed657894c6a13e1421f58c766cf55948` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. A UART and GPIO simulation checked the module setup frame, route changes, a changed pairing ID during setup, and isolation of bytes queued for the previous route. A panel simulation checked the Wireless MIDI menu, the pairing ID, and the RF indicator. The simulated controller sent SysEx to the selected route and accepted incoming RGB feedback over the radio path. The owner subsequently reported the Gold trial working with a MIDI Mate on FW 2.0.

## Verified 0.2.17 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.17. The UF2 block check confirmed that the RAM image loads into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001b4ff`, 437 blocks | `1476632005dab9764efff707a8e8ff777a4cf4c353d14d765a324da609b90935` |
| `open_captain.uf2` | `0x10000000–0x1001bdff`, 446 blocks | `0cfa78c51aec3a6e2ff9116ce4721b921cf7182ee659bccf75649d0e187c7215` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. They covered Track Start persistence, outgoing and incoming clock launches, clock loss, cancellation, and recorded event timing. The example files loaded from a simulated FAT drive and played the first message on the beat and the second 250 ms later. A panel simulation checked the six-item menu and all playback cues. Offline Chrome imported a setup folder and ZIP, checked binary backup integrity and a corrupt ZIP, and verified the restore preview and exported files. Physical testing remains open.

## Verified 0.2.16 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.16. The UF2 block check confirmed that the RAM image loads into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001b2ff`, 435 blocks | `e183161be090f5168d1a981be4c25c405da288929e9812a64f418eccf6cfb427` |
| `open_captain.uf2` | `0x10000000–0x1001baff`, 443 blocks | `c434f4cf9a8f9b453f91a4a7a3a1e8a15e491dd27503fcf306bb0698350e9386` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. They covered Tap LED menu selection, brightness, persistence, and existing MIDI Clock settings. A panel simulation checked the five-item menu and Tap LED screen. A decoder simulation verified one step per two valid transitions in both directions, bounce cancellation, and push debounce. Mechanical one-notch operation still needs testing on hardware.

## Verified 0.2.15 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.15. The UF2 block check confirmed that the RAM image loads into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001b0ff`, 433 blocks | `f23196c55bd76cc7125f68b1a880987cb572bc3cce9a3e7d6b886ef90dcd2a1b` |
| `open_captain.uf2` | `0x10000000–0x1001b8ff`, 441 blocks | `d4b4ae04dd313d7a84644d17eeed98c8de8db6c09e18b495d138ba68e384171d` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. They check the dim and bright LED values in local tap tempo, pulse width limits, Send and Follow pulse timing, and a tempo change that does not restart a completed flash mid-beat. The appearance of the new pulse on the pedal remains a bench check.

## Verified 0.2.14 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.14. The UF2 block check confirmed that the RAM image loads into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001afff`, 432 blocks | `daea34d805823fb279aaf9ecde8925a2d6b382042081f7eabdd8e272ae4d1e9b` |
| `open_captain.uf2` | `0x10000000–0x1001b7ff`, 440 blocks | `f2fafe01de232189c417e600c94f86a82f0185b28f449c2c94103d9e021f92f8` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. The clock tests cover pulse deadlines across timer wrap, a stalled loop, tap tempo changes, page changes, filtering competing input, batched USB clocks, loss of signal, and settings recovery. A simulated setup session retained the clock mode after reload. Panel simulation checked the clock menu and external tempo status. Physical USB and DIN timing remain bench checks.

## Verified 0.2.13 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.13. The UF2 block check confirmed that the RAM image loads into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x2001a5ff`, 422 blocks | `e523b0191769a346581bc0dc9911c887dc237f48e9e639cd84a646c4da19d455` |
| `open_captain.uf2` | `0x10000000–0x1001aeff`, 431 blocks | `2f16816a497e37af6746822a9d5fb0af4ca7ca29312753be80f11378a29eb5a3` |

Host tests passed with and without AddressSanitizer and UndefinedBehaviorSanitizer. A simulation using the production boot flow, USB callbacks, and RAM-backed FAT store checked ejection and remount gating, repeated setup sessions, reloading an edited active page, fallback after deletion, and fresh MIDI announcements when returning to play. Simulated panel checks covered the menu, setup prompts, and BOOTSEL cue. Host eject and USB re-enumeration still need to be checked on the pedal.

## Verified 0.2.12 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.12, and the UF2 block check confirmed that the RAM image loads only into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x20019fff`, 416 blocks | `8c090799d2c319b51bcb805136e5be8a066c4decfae21317bad43ea049489b5e` |
| `open_captain.uf2` | `0x10000000–0x1001a6ff`, 423 blocks | `ed53d27ffaf0479079c32527fa4f5828013cfb2429c83576c92453a9fef542e3` |

Host tests verified rotary menu navigation, both menu items, and canceling without sending preset footswitch actions. The tests also passed with AddressSanitizer and UndefinedBehaviorSanitizer. The panel simulation rendered the menu and kept the BOOTSEL cue visible for one second at full brightness. A simulated power-on verified that the boot shortcut draws the cue before calling the boot ROM and that the other power-on shortcuts still dispatch to their expected modes.

## Verified 0.2.11 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.11, and the UF2 block check confirmed that the RAM image loads only into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x20019eff`, 415 blocks | `3136bde9e19a5ed2b62e11169f7c437339048d2080eb7b8a9cfe29816a84e001` |
| `open_captain.uf2` | `0x10000000–0x1001a4ff`, 421 blocks | `22aaa7ba9370e09975ca4c5b35ca0538d4a165cc4d6fefbe1c2f3cb67cb734ab` |

Host tests checked rotary menu navigation, muted local controls in calibration, rechecking inputs before resuming expression output, and MIDI display text and expiry. A simulated panel rendered the MIDI line alongside BPM, track status, expression, and battery. A scripted wizard run passed cancellation, reset, and save failure while exercising its background service callback. The host suites also passed with AddressSanitizer and UndefinedBehaviorSanitizer.

## Verified 0.2.10 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.10, and the UF2 block check confirmed that the RAM image loads only into SRAM and the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x200197ff`, 408 blocks | `c4de855f3f5cb994333ac3d8b875afa1ac765711ed93b350023179f2755bb839` |
| `open_captain.uf2` | `0x10000000–0x10019dff`, 414 blocks | `cd6eeeb9f6953d0cb78e83c8ca5bda22cefe5a1b7e4934325136a930ee2707e8` |

The expression input test models voltage recovery after the jack probe. It reproduces idle heel CC traffic with the 0.2.9 driver and verifies that 0.2.10 stays quiet at heel, mid-travel, and toe with both calibration polarities covered. The host tests also passed with AddressSanitizer and UndefinedBehaviorSanitizer.

## Verified 0.2.9 images

Both images passed the Pico SDK 2.2.0 cross-build. Picotool identified version 0.2.9, and REA found zero missing or invalid blocks. An independent check confirmed that the persistent image ends before the setup volume and the RAM image loads only into SRAM, with no linked flash erase or program functions.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x200197ff`, 408 blocks | `83828dfa7f3158e2cd5a9bde48956c486c5112ff8dc06a23181a5a96fe7d9e12` |
| `open_captain.uf2` | `0x10000000–0x10019dff`, 414 blocks | `a82651764cef25fc98f8cb2eb5ce90438357028779701e133ae8ac80b0424665` |

The new host test runs the firmware's input driver with modeled ADC inputs, including slow charging, a stale first ADC conversion, and a shared transient during CC74 switch presses. It checks that those presses generate CC74 with no CC1/CC7 from modeled open jacks. A simulated panel verified that the expression row and bar disappear when the input is lost. The hardware response to the revised probe remains to be checked.

## Verified 0.2.8 images

Both images passed the Pico SDK 2.2.0 cross-build and picotool identified them as 0.2.8. REA found zero missing or invalid blocks. An independent check confirmed that the persistent image ends before the setup volume and the RAM image loads only into SRAM, with no linked flash erase or program functions.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x200196ff`, 407 blocks | `c0cc5fd24e1a9bd39ee1b7843517d2ffc9b22696e43ca2242df8e45f28157060` |
| `open_captain.uf2` | `0x10000000–0x10019cff`, 413 blocks | `889c82a1dd14ec019dc2bdb21350cf55ae0c3fa158508256de10e94bce1aa428` |

Host tests cover the rotary button opening and confirming the picker, the optional MIDI toggle, and two incoming switch gestures producing 120 BPM and outgoing CCs. Offline Chrome loopback checks verified the LED color and off packets, switch gestures, timed taps, and the selected-switch link. The behavior on the pedal remains a bench check.

## Verified 0.2.7 images

Both images passed the Pico SDK 2.2.0 cross-build and picotool identified them as 0.2.7. REA found zero missing or invalid blocks. An independent check confirmed that the persistent image ends before the setup volume and the RAM image loads only into SRAM, with no linked flash erase or program functions.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x200195ff`, 406 blocks | `2d0f48b153d46bd4c8981485b5a1b5162052deb49d1ef30bc1458623dec66720` |
| `open_captain.uf2` | `0x10000000–0x10019bff`, 412 blocks | `9bcd495f14dae43f0a31fb6b7e88b63795d34d96c920b4bde8d7851258cdcd34` |

The expression driver compares ADC readings under the RP2040 pad's weak pulls and then releases the pulls before measuring pedal position. The host tests cover simulated open-input drift, loss of a connected input, and recovery. The actual jack circuit and the presence thresholds still need a hardware check. [RP2040 datasheet](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf)

Host tests passed with AddressSanitizer and UndefinedBehaviorSanitizer. They cover named previews, invalid targets, cancellation, page recall, and the Scene/Stomp CC values. A simulated panel rendered the picker. Offline Chrome imported both examples, accepted a new picker assignment, and blocked invalid page-load CC values.

## Verified 0.2.6 images

Both RP2040 builds passed with Pico SDK 2.2.0 and were identified as 0.2.6 by picotool. REA found zero missing or invalid UF2 blocks. An independent check verified each block's address, confirmed the flash image ends before the setup volume, and confirmed the RAM ELF load ranges lie in SRAM with no linked flash erase or program functions.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x20018cff`, 397 blocks | `77d5d297afd39e0c4719bdc98bc71a6f66e6b968d9b4a778c68044d740ff860a` |
| `open_captain.uf2` | `0x10000000–0x100192ff`, 403 blocks | `b8bce9b5c41a10700d96403f026112326373b39d6a3753f43594af88c611f3ee` |

The host suites passed with AddressSanitizer and UndefinedBehaviorSanitizer. A simulated calibration session covered the held boot controls, noisy and short captures, reversed polarity, cancel, reset, and save failure. The ADC sampler uses the board's existing 12-bit expression inputs. [Raspberry Pi Pico SDK ADC documentation](https://www.raspberrypi.com/documentation/pico-sdk/hardware.html#hardware_adc)

## Verified 0.2.5 images

Both RP2040 builds passed with Pico SDK 2.2.0. REA found zero invalid or missing blocks. An independent UF2 check and ELF inspection confirmed that the RAM build stays in SRAM, has no linked flash erase or program functions, and that the persistent image ends before the setup volume.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x20017dff`, 382 blocks | `4bf657a89bf297c99192601f9eae9bb99b5e88334445031dfcc6645bc3e74f99` |
| `open_captain.uf2` | `0x10000000–0x100184ff`, 389 blocks | `d984768797b366bd3be2dc16a09b5466e1179c67c1ea739b9f2b42849375430e` |

The controller and storage suites passed with AddressSanitizer and UndefinedBehaviorSanitizer. The actual Scene/Stomp files passed through the RAM FAT store, controller, and simulated display. The first-boot symptom was reported on hardware after a prior flash and resolved on reboot. Its cause is unconfirmed. Version 0.2.5 initializes performance USB after loading the page, tries other presets after a load failure, and displays switch and setup diagnostics for a repeat test.

## Verified 0.2.4 images

Both RP2040 builds passed with Pico SDK 2.2.0. REA found zero invalid or missing blocks, and an independent check verified all UF2 addresses. All RAM trial ELF load ranges lie in SRAM, with no linked flash erase or program functions.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x200176ff`, 375 blocks | `0a34fbcf22045abceea22d0853a771e42cd4486f8e20ce7b20195a25ada71288` |
| `open_captain.uf2` | `0x10000000–0x10017cff`, 381 blocks | `878002d46c804d6377c5868d9294326493b117ded3311fef5336459cc1361c66` |

The host suites passed with AddressSanitizer and UndefinedBehaviorSanitizer. All 29 factory SuperMode pages, both examples, and the owner's Scene/Stomp pages parsed with zero unknown fields. A host run through the RAM-backed FAT store, controller, and simulated panel verified the large Scene/Stomp action labels, both palettes, the program override, the optional voltage, and the tuner. The existing rig's CC output, page changes, host LED feedback, and page recall also passed in that simulation.

## Verified 0.2.3 images

Both builds passed the RP2040 cross-build with Pico SDK 2.2.0. The host controller and RAM disk suites passed with AddressSanitizer and UndefinedBehaviorSanitizer. The parser accepted 29 factory SuperMode pages and both example presets with zero unknown fields.

| Image | UF2 payload addresses, inclusive | SHA-256 |
| --- | --- | --- |
| `open_captain_ram_trial.uf2` | `0x20000000–0x200172ff`, 371 blocks | `d579a96ca61cb621c499e4134bf507ccee0901aec4529db838b363f0e9fd9915` |
| `open_captain.uf2` | `0x10000000–0x100178ff`, 377 blocks | `9c2d19bbf08229b821cc1f3f40df54ab8957bc3980edd7598c63e9cc3eee9a77` |

REA found no missing or invalid blocks in either image. An independent address check verified each UF2 block, and the RAM trial's ELF has only SRAM load ranges and no linked flash erase or program functions. The first RAM trial rendered USB Setup and SuperMode upside down on the tested pedal. Stock FW5 booted after power cycling. A host capture verified the corrected 180° pixel output for USB Setup, SuperMode, and the tuner. The owner subsequently confirmed the display rotation fix on the tested pedal.

The 0.2.3 startup test runs the display driver with simulated SPI, PWM, and time, covering USB Setup, SuperMode, and a preset with zero brightness. The driver writes all 60 SPI strips with panel output blanked, enables scanout, keeps the backlight dark for another 100 ms, and ramps it over 50 ms. The timing runs in the display poll loop, so it adds no blocking delay to the MIDI loop. The owner confirmed that the revised sequence resolved the visible startup band on the tested pedal. [ST7789V display-off and display-on commands](https://files.seeedstudio.com/wiki/Grove-1.2inch-ips-display/ST7789V_SPEC_V1.2.pdf#page=192) · [Pimoroni ST7789 initialization](https://github.com/pimoroni/pimoroni-pico/blob/main/drivers/st7789/st7789.cpp#L998-L1015)

After the persistent 0.2.1 test, the owner entered BOOTSEL with footswitch 1 and the encoder button and confirmed that stock FW5 booted again.

The existing Scene/Stomp preset pair was checked with the compiled controller and RAM-backed FAT store. The test covered the first scene and stomp commands, UP navigation and its CC102 notification in both directions, incoming RGB SysEx, and STOMP recall after remount. The owner then confirmed the Scene/Stomp workflow, including page recall and host LED feedback, on the connected rig.
