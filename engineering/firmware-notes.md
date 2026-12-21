# FW5.17.1 firmware notes

Open Captain targets SuperMode on the ten-switch RP2040 board. The same flash image targets Gold, Blue, and STD. The RAM trial lets you check a unit before installing the flash image.

## What has been checked

| Area | Checked offline | Bench work |
| --- | --- | --- |
| SuperMode | All 29 factory SuperMode pages and every example page parse. Controller tests cover switch events, MIDI feedback, tap tempo, and page picker preview, cancel, and load. | Scene selection, stomp toggling, page changes, and host-driven LED feedback passed in the owner’s real rig on 0.2.3. Check the 0.2.7 picker and its page-load notifications on hardware. |
| Display | Simulated panel writes verify first-frame blanking, panel-on timing, the backlight ramp, palettes, expression, BPM, and switch and setup status. | The owner confirmed the 0.2.1 rotation fix on the tested pedal. A slow-motion capture showed a brief bright band across the upper display on 0.2.2. The owner confirmed that 0.2.3 starts cleanly on the tested pedal. Check the new display on the next update. |
| USB setup | The host test exercises the actual RAM-backed FAT volume, including creation, upload, remount, page history, and track handling. | The persistent 0.2.1 build loaded the Stage page after normal power cycles on the tested pedal. The owner confirmed last-page recall with the two-page Scene/Stomp rig on 0.2.3. Broader host compatibility remains open. |
| Expression | Tests cover calibration, reversed CC, persistence across FAT remounts, input detection under a modeled disturbance during a switch press, and a resting pedal with slow ADC recovery after a jack probe. | The owner confirmed calibration on 0.2.6 and the heel jitter fix on 0.2.10. Check menu entry, saving, and cancellation on 0.2.11. |
| USB and wired MIDI | USB MIDI framing, running status, local feedback, and USB-to-DIN and DIN-to-USB CC and SysEx forwarding pass host tests. The firmware includes keyboard, mouse, and consumer HID. | The owner confirmed USB MIDI output using a browser MIDI tester during the RAM trial. The 0.2.3 Scene/Stomp rig confirmed USB MIDI output and incoming RGB feedback. Check DIN, HID, and additional MIDI input behavior on hardware. |
| Kemper Player preset | The parser enables Player packets only for opted-in pages. Host tests cover rig name feedback, effect state, tuner packets, and stepping from a rig chosen on the Player. | Check the example with a physical Profiler Player and verify tuner calibration. Change rigs on the Player and confirm that it reports them and that the next slot or bank press starts from that rig. |
| Time Engine | Runs in SuperMode and supports recordings with resolved MIDI data. The storage test covers the factory end marker and round-trips MIDI and SysEx. | Compare imported, populated factory tracks with the OEM playback. |
| Optional hardware | The shared flash image starts wired and supports live radio switching. The RAM trial uses wired MIDI. Both default images keep charging disabled. | The owner reported wireless working with the 0.2.18 Gold trial and a MIDI Mate on FW 2.0. The unified 0.2.19 image still needs a [hardware check](../site/content/docs/docs/gold-radio.md). |

The flash build uses a 512 KiB setup volume. The RAM trial uses a 64 KiB volatile drive and a smaller Time Engine playback buffer. A full power cycle returns control to the firmware installed in flash. See the [RAM trial and stock recovery guide](../site/content/docs/docs/recovery.md).

### MIDI load bench check

Use a Gold, a bidirectional USB MIDI host, a timestamped DIN capture, and a paired MIDI Mate for the wireless run. Record the firmware build and device variant. Disable software MIDI echoes while checking the pedal's MIDI thru.

1. Boot the pedal and snapshot [MIDI diagnostics](../site/content/docs/docs/supermode.md#midi-diagnostics) over USB. Send a numbered CC burst at the DIN input while changing pages and sweeping expression. Capture the forwarded USB messages and check for missing or reordered values. Send a separate burst of USB feedback and check that the rings settle on the last host state.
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

The firmware was written from the observed interfaces and public protocol references. The source tree contains original code, original example pages, and the attributed FatFs dependency.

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

The trial uses stock's per-page `battery_charge` switch, start window, sudden-drop check, and upper cutoff. It also deasserts the output when supply sense drops below 4.0 V, battery sense drops below 1.90 V, the page turns charging off, or the pedal enters USB Setup or expression calibration. Unlike stock, it also stops after 4 hours of charging or a 20 mV negative delta V on the averaged battery sense, and stays off until USB power is removed. The performance-mode watchdog resets the pedal, and with it GP6, if the loop stalls.

1. Keep a setup backup. With the pedal powered off, fit a matching pair of rechargeable NiMH AA cells. Use the same external power source that worked with stock on this unit.
2. Enter [BOOTSEL](../site/content/docs/docs/recovery.md#enter-bootsel-from-open-captain) and copy `open_captain_10s_charge_trial.uf2` to `RPI-RP2`.
3. In USB Setup, copy the [Charge test preset](../examples/charging/page0.txt) to a free `OPENCP/supersetup/pageN.txt` slot. Eject the drive and hold **E**. Use **Page Picker** to open **Charge test**.
4. Watch the battery icon in the lower left. A lightning bolt indicates that the firmware has enabled GP6. A GP29 estimate of 3.1 V exceeds stock's 2.8 V start threshold. Switch to a preset with `battery_charge = [off]` after checking and verify that the bolt clears if it was shown.

`display_battery` controls the idle icon independently of `battery_charge`. The icon fill maps the GP29 estimate from 2.0 V to 3.0 V. The bolt redraws when GP6 changes, including at the same fill width. Set `debug_power = [on]` in `[GlobalSetup]` or check **Power readings (debug)** in the editor to show both voltage estimates. Compare the readings with USB connected and on battery power alone.

Stock's display routine derives its fill from the GP29 reading in 40 mV steps starting at 2.0 V. It skips drawing at `0x10009576` if the width matches the previous width. The color check at `0x1000957a` runs after that branch and uses orange when GP6 is high, so a charging transition can leave the previous color visible.

The controller tests check the voltage boundaries, sudden-drop behavior, cutoff, and stopping when power or permission is lost. Checking charge current requires a separate electrical measurement.

## Mini 6 and Nano 4 board maps

The RAM trials use the switch GPIO maps from MAX and the matching PySwitch definitions. The LED chain is on GP7 with three pixels per switch and the bottom row's two side pixels swapped. The trials reuse the 240 × 240 ST7789 driver and the GP16/17 MIDI UART. The compact targets initialize the switch inputs, LEDs, display, and UART. The 10s encoder, ADC, and power-control pins are omitted from compact initialization. Hardware and stock recovery verification are still pending. [MAX board maps](https://github.com/MC-Music-Workshop/midi-captain-max/tree/64c58fced71728423c20baad501078cd7f803ecd/firmware/dev/devices) · [PySwitch board maps](https://github.com/Tunetown/PySwitch/tree/955fdd076a51ecf01eb8a15c917b20fe2c915a97/content/lib/pyswitch/hardware/devices)

## Duo and One board maps

KEY0 is GP11 on both targets. The Duo also uses GP9 for KEY1. The GP7 pixel chain starts with the KEY0 ring. DIP 1 uses GP0 on Duo and GP2 on One. The 3-digit LCD uses UART1 at 9600 baud on GP4/5. Its frame is `A5 <left segments> <middle segments> <right segments> 5A`, transmitted three times at 40 ms intervals. Wired MIDI uses UART0 on GP16/17. The C display driver and DIP menu control use the published board maps. Physical RAM trial and bootloader entry still need verification. [MAX hardware reference](https://github.com/MC-Music-Workshop/midi-captain-max/blob/64c58fced71728423c20baad501078cd7f803ecd/docs/hardware-reference.md#duo2-2-switch)

## EXP/SW board map

The reference was `EXPSWCAPTAIN_FW1.2.uf2`, SHA-256 `6ac8df94162e0b5f8a81a1bf3539c1182b5f15c4094220e686396056467228e5`. REA 7.0.0 verified 1,538 RP2040 UF2 blocks and extracted `0x10000000–0x100601ff`, SHA-256 `99465e99f0272e88496ff9e1bb3a686cdb72f8eba612e2779a5ff42e850c6614`. The Reset vector is `0x100001e2`. Strings show an Arduino-Pico 4.5.4 and Adafruit TinyUSB build with the Feather RP2040 board definition. The image was disassembled with Xcode's `llvm-objdump` for Thumb. Arduino `pinMode`, `digitalWrite`, `digitalRead` and `analogRead` are at `0x1004acc4`, `0x1004ad84`, `0x1004adc8` and `0x1004abe4`.

The device has no footswitches. It has two TRS inputs, a 240 × 240 display, a rotary encoder and three LEDs. The configuration menu replaces SuperMode pages. [Product listing](https://reach.dog/shop/paintaudio/products/midi-captain-nano-4-controller-with-hid-multi-state-cycling-copy)

| Function | Pins | Evidence |
| --- | --- | --- |
| CH1 jack tip / ring | GP26 / GP27 | Mode routine at `0x100039f0`. EXP drives one contact high and reads the other on the ADC. A polarity flag swaps them. SW pulls up the tip with the ring low, or both for a two-button switch. |
| CH2 jack tip / ring | GP29 / GP28 | Same routine, mirrored pin order. |
| Per-channel input | GP22 (CH1), GP21 (CH2) | Pulled up in `0x100039f0`. `0x10004278` draws the channel value while the pin is low. The manual does not mention them, and [hiper-midicaptain](https://github.com/nicola-lunghi/hiper-midicaptain) lists them as unassigned. Purpose unconfirmed. |
| Display | ST7789 240 × 240. CS GP13, DC GP12, MOSI GP15, SCK GP14, no reset. GP8 backlight | Static constructor at `0x1003e5f2`, setup at `0x1003e798`. Same pins as the 10s. |
| Encoder A / B / push | GP3 / GP2 / GP4 | Pulled up at `0x1003e7e4`. Quadrature at `0x10019df4`. Push with hold timing at `0x10023bf8`. |
| LEDs | 3 pixels, GP7, NeoPixel type 6 (RGB, 800 kHz) | Constructor call at `0x1003e60c`. Same PIO program as the Adafruit NeoPixel ws2812 program. |
| Wired MIDI | GP16/17 pulled up, 31,250 baud | `0x1003e7fc` and `0x1003e848`. Whether a DIN or TRS MIDI port is fitted is unknown. |
| GP1 | Pulled up. Its one read at `0x1003e834` is discarded | Probably left over from 10s code. |

USB exposes MIDI ("PaintAudio MIDI"), a HID keyboard ("PaintAudio Keyboard") and, only when GP4 is low at boot, a mass-storage device ("PaintAudio Flash") (`0x10015614`). Settings use Arduino EEPROM emulation: `EEPROM.begin(1024)` and the magic byte `'O'` at address 0 (`0x10015850`). The stock update page enters BOOTSEL with Arduino's 1200-baud touch on the CDC port. The flash size is unknown. The Feather definition assumes 8 MiB. EXP/SW support is a RAM trial only until someone runs `picotool info -a` on a unit and the persistent offsets can be chosen.

The RAM trial sets each jack's mode from the global **CH1 Jack** and **CH2 Jack** menu settings. Switch modes never drive a contact high. Expression modes drive the reference contact at 2 mA. The trial maps the first two pixels to CH1 and CH2, takes GP3 as encoder A, and leaves GP21, GP22 and GP1 unused. Each of these choices is unverified on hardware.

## Lite 8 board map

The reference was `MIDICaptainLite_FW5.17.2.uf2`, SHA-256 `f906e499fdb8683dc2e717790d527d1795b34bc21a8fb4aa4678eac47ecb0485`. Its 5,503 UF2 blocks extract to `0x10000000–0x10157eff`, SHA-256 `99a13cce588ec12be56e474d7c6ce668041cad464db4b0ca11565dcecc351b3e`. The Reset vector is `0x100001e2`. It uses the same Arduino-Pico 4.5.4 and Adafruit TinyUSB Feather RP2040 build as EXP/SW and 10s FW5.17.1. The Arduino GPIO helpers match EXP/SW byte for byte at `pinMode` `0x10050dc0`, `digitalWrite` `0x10050e80`, `digitalRead` `0x10050ec4` and `analogRead` `0x10050ce0`. Functions were decompiled with Kuna 1.1011 as a raw `ARM:LE:32:Cortex:default` Thumb image at base `0x10000000`. Call sites were found with `llvm-objdump`.

The hardware matches the 10s except that there are eight switches. Stock pages use `[key1]`–`[key4]` and `[keyA]`–`[keyD]`.

| Function | Pins | Evidence |
| --- | --- | --- |
| Switches 1–4, A–D | GP1, 25, 24, 23, 9, 10, 11, 18, pulled up | Setup at `0x100428f8`. Scan at `0x1000718c`. The 10s order without GP20 (top right) and GP19 (E). |
| Encoder push / A / B | GP0 / GP2 / GP3, pulled up | Push at `0x10007138`. Quadrature at `0x1002aed0`. Same as the 10s. |
| Expression 1 / 2 | GP27 / GP28 ADC, sampled while GP22 / GP21 read low | `0x100138d0`. GP21/22 are pulled down at `0x100429a0`. 10s FW5.17.1 configures GP21/22 the same way at `0x10042f48`, so they look like jack-detect contacts. |
| Display | ST7789 240 × 240 on SPI1. SCK GP14, MOSI GP15, CS GP13, DC GP12. GP8 PWM backlight | `0x1000a5fc` and `0x1000a5a4`. `init(240, 240)`, rotation 2. Same as the 10s. |
| GP19 | Output, driven high 10 ms before the display is initialized | `0x10042aba`. On the 10s GP19 is switch E. Probably display or LED power. Unconfirmed. |
| LEDs | 24 pixels on GP7, NeoPixel type 6 | Constructor call at `0x1002db38`. The 10s calls the same constructor with 30 pixels and type 6, so Lite should use the 10s colour order. The order of pixels per switch is unverified. |
| Wireless | GP4/5, 9,600 baud configuration, 31,250 baud MIDI, 17-byte checksum | `0x10042834` and `0x1002ddc6`. Same as the 10s routine. |
| Battery and charging | GP26 supply, GP29 battery, GP6 charge enable | `0x10008f88`. GP6 is written low at boot. Stock pages carry `BATTERY_CHARGE`. |
| Wired MIDI | UART0 on GP16/17 | `0x100428f8`. |

Stock mounts a 4 MiB Arduino filesystem at flash offset `0x400000` (`0x1002db2c`). It also links the Feather defaults, `0x103ff000–0x107ff000` for the filesystem and `0x107ff000` for EEPROM (`0x1004c41c`). An offset of `0x400000` aliases over the firmware on any chip under 8 MiB, so a Lite 8 has at least 8 MiB of flash. Recovery uses the same 1200-baud `MIDICAPTAINBOOT.HTML` page as the other FW5 models.

The RAM trial reuses the 10s drivers with switches 1–4 and A–D. D takes over E's role as the back and resume switch, because the Lite 8 has no E. The trial drives GP19 high 10 ms before the display starts and leaves GP21/22 unused. It uses the 10s LED order, including the swapped side pixels on the bottom row. None of this is verified on hardware.

## Verify locally

Run the host tests from the README. To check the factory pages, set `factory` to the `MIDICAPTAIN 10S FS文件` folder in the extracted bundle.

```sh
./build-host/captain_check "$factory/supersetup/"*.txt examples/*/page*.txt examples/*/supersetup/page*.txt
picotool info -a build-ram-10s/firmware/open_captain_10s_ram_trial.uf2
picotool info -a build-rp2040/firmware/open_captain_10s.uf2
```

The RAM trial does not include the flash storage driver. The persistent build links from `0x10000000` and includes the Pico SDK boot stage. It bounds setup-drive access to flash offsets `0x080000–0x0fffff`, keeps page history in the sector at `0x07f000`, keeps a write journal at `0x07c000–0x07efff`, and refuses access if the executable overlaps any of them.

Each 4 KiB drive sector is rewritten through that journal, so a power cut leaves the old or the new contents. The driver copies the new contents into one of two rotating slots at `0x07d000` and `0x07e000`, then appends a checksummed commit record to the log sector at `0x07c000`, then erases and programs the target, and then marks the record done. On the first drive access after boot, it finishes any committed record that is not marked done. A sync costs two erases instead of one, and the log sector is erased once every 128 syncs. The host test cuts power before and halfway through every erase and program of a sync, and of the replay that follows. This protection has not been checked on hardware. The matching stock UF2 covers the setup-drive range, so save those pages separately before rolling back.

## Hardware results

Per-release image hashes are in each GitHub release. Earlier per-version check logs are in the git history of this file.

Confirmed on hardware:

- **Rollback:** after the persistent 0.2.1 test, BOOTSEL with footswitch 1 and the encoder button returned to stock FW5.
- **Display:** the 0.2.3 fix for the upside-down panel and the revised startup sequence removed the inverted image and the visible startup band.
- **Scene/Stomp:** the owner's preset pair worked on the connected rig, including page recall and host LED feedback.
- **Wireless:** the Gold trial worked with a MIDI Mate on FW 2.0.

Still open on hardware:

- A first-boot failure seen once on 0.2.4 cleared on reboot. Its cause is unconfirmed.
- Expression probe response, rotary one-notch operation, physical USB and DIN clock timing, the tap LED pulse, and the 0.2.17 Time Engine and 0.2.19 wireless routing.
- Charging, as listed in the [roadmap](../ROADMAP.md#charging-trial).
- DIN MIDI input now arrives through a DMA ring (UART0 RX into a 1 KiB ring of DR words, about 80 ms of continuous input) instead of polling the 32-byte FIFO. It builds for every target but is untested on a pedal. Repeat the DIN CC burst from the check list during a display redraw and a settings save, and confirm the overrun counter stays at zero.
