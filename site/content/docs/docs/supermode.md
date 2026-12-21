---
title: SuperMode setup
---

## Edit pages in your browser

1. Open the [Preset Editor](/editor/) and select your **Captain model**. The switch layout and display preview follow that model.
2. **Open pages** accepts multiple `pageN.txt` files. Use **Current page** to switch between drafts. **New page** and **New starter preset** use the first free slot. The starter adds Program Changes, LED colors, and the model's menu shortcut. Choose a footswitch, gesture, and cycle step to edit its commands.
3. Use **Configuration text** for advanced or imported settings. Structured edits preserve other settings and comments. Export uses UTF-8 with LF line endings. The display preview illustrates the selected layout and palette.
4. Use [Apply to OPENCP](#apply-preset-edits-to-the-pedal) to write the open pages to the pedal. To install manually, use **Download page** or **Download all (.zip)** and copy the `pageN.txt` files to `OPENCP/supersetup`. Use `page0.txt` through `page99.txt`, picking a free slot or replacing the intended page. See [USB Setup](#usb-setup) to return to play and try the changes.

**Check page** validates the preset. Select a line number to fix an error before downloading. Unknown settings and assignments for unavailable switches are shown as warnings and preserved in downloads.

**Check navigation** previews `[preset][N]`, `[preset][value_inc]`, and `[preset][value_dec]` for every open page. It follows each gesture's command list, skips empty slots, and wraps from 99 to 0 or from 0 to 99. Open all pages you intend to keep on the pedal for a matching preview. Missing destinations are warnings, and you can select a result to jump to its switch and gesture. When you move a page to a new slot, update any direct links to its old number and remove the old file from the setup drive if you no longer use it.

Open pages and recent edits are autosaved in this browser and return after a reload. **Undo** and **Redo** apply across switches and pages in the current editing session. In **Configuration text**, use **Ctrl+Z** or **Command+Z** to undo and add **Shift** to redo. If another tab updates the saved drafts, choose **Keep this tab's version** or **Load the other version**. If browser storage (IndexedDB) is unavailable, download your pages to keep them.

Under **LED colors**, pick an idle or cycle step preset to set the whole ring. Choose **Custom hex** to enter one RGB value for the ring or up to three bracketed values for individual LEDs.

In the configuration text, footswitch sections match the pedal labels, with `[key1]` through `[key5]` across the top and `[keyA]` through `[keyE]` across the bottom. Use `short_dwN`, `longN`, `short_upN`, `long_upN`, and [`doubleN`](#double-press) to assign gestures, with matching `_name` fields for display labels. Adjacent commands run in order. A long hold runs the down and long actions before long release. When the current step has neither `longN` nor `long_upN`, a long press ends with `short_upN`, so a momentary switch always sends its release. Stock firmware skips the short release in that case. Assign `[preset][value_inc]` or `[preset][value_dec]` to step through presets.

### Double press

Add `doubleN` for an action on a second quick press, with `doubleN_name` for its label. The first press still runs `short_dwN` at once. Its `short_upN` waits up to 300 ms for a second press, and a second press in time runs `doubleN` in its place and advances the cycle. Switches without a double press keep their timing. Set the window under `[GlobalSetup]` with `double_ms = [100]` to `[1000]`, or with **Double press window** in the editor. Put the single-press action on `short_upN` so a double press does not also run it.

```text
[key1]
short_up1 = [1][CC][20][127]
double1 = [1][CC][21][127]
```

### CC ramps

`[channel][CCRamp][CC][start][end][ms][release]` sweeps a CC from the start to the end value, for a volume swell or filter sweep without an expression pedal. The duration is 10 to 60000 ms. The last field sets what happens when you release the switch.

| Release | Behavior |
| --- | --- |
| `hold` | Stop and keep the current value |
| `reset` | Jump back to the start value |
| `reverse` | Sweep back to the start at the same speed. Pressing again continues from there. |

```text
[key1]
short_dw1 = [1][CCRamp][7][0][127][2000][reverse]
```

Assign the ramp to a press, hold, or double press to tie it to the switch. On `short_upN`, `long_upN`, or an expression endpoint it runs to the end by itself. A ramp sends at most one message every 10 ms, and only when the value changes. Up to four can run at once, a new ramp on the same channel and CC replaces the old one, and a page change or [MIDI panic](#midi-panic) cancels them all.

### Simulate a preset

Open **Preset simulator** and select **Run current drafts**. Choose Tap, Press, Hold, Release, or Double press, then click a virtual footswitch. Tap runs a short press and release. Hold presses the switch if needed and runs its hold action. Select Release to run the corresponding release action and advance its cycle. The preview shows the display, ring colors, and MIDI messages by output with raw bytes. Open linked pages in the editor before running the preview to exercise page changes. Run again after editing to load the latest drafts and reset the cycle states.

The simulator runs the firmware’s switch logic in the browser and previews outgoing MIDI locally. Use the pedal to test saved Time Engine tracks and USB HID.

### Mirror the pedal in the editor

Open **Live mode** in the Preset Editor, choose **Connect pedal**, and grant the browser MIDI and SysEx access. The editor picks the ports named Open Captain, or you can select them. It then shows which switches are held and the color of every ring as the pedal sees them. Pressing a switch on the pedal selects it in the editor, along with its page when that page is open.

Click a switch in the panel to run its gesture on the pedal. This uses the [external control CCs](#external-midi-control), so the page on the pedal needs `externalmidicontrol = [on]`. Live mode works over USB while the pedal is playing, and reports stop when you close the panel's connection or the tab. USB Setup disconnects it. The pedal keeps running its installed pages until you apply your edits.

### Edit presets from an AI assistant

An experimental [MCP](https://modelcontextprotocol.io/) server lets an AI client edit pages from plain-language requests, such as "switch 3 toggles CC 22, red when on". It gives the client the syntax guide, the firmware's parser, and the simulator. The client gets each edit as a diff that has been checked by the parser, and the server never reads or writes files itself. Review the diff before you let the client save it.

Clone the [repository](https://github.com/Maikuh/open-captain), then add the server to your client. It needs Node 22.18 or newer and no other packages.

```json
{
  "mcpServers": {
    "open-captain": { "command": "node", "args": ["/path/to/open-captain/scripts/preset-mcp.ts"] }
  }
}
```

The page text you share goes to the AI service your client uses.

### Learn a MIDI sequence

1. In the editor, select the page, footswitch, gesture, and cycle step you want to assign. Choose **Learn MIDI** and grant the browser MIDI access.
2. Select the MIDI input from your controller or DAW. Choose **Include SysEx** and grant the additional browser permission if you want to learn SysEx. Choose **Start capture**, send the messages, then choose **Stop capture**. The editor captures Control Change, Program Change, Note On, Note Off, and opted-in SysEx. It skips clock and other unsupported messages.
3. Review the messages and their hex bytes in order. Use **Remove** to drop stray messages or **Capture more** to add to the sequence. Choose **Append sequence** to keep existing commands, or **Replace commands** to use the captured sequence for that gesture and step. Download the page as usual to install the change on the pedal.

MIDI Learn preserves message order, channel, and wire numbers. It sends the sequence without the gaps between the original messages. Note Off plays as Note On with velocity 0. A capture can hold up to 32 messages and each SysEx may contain up to 64 bytes, including `F0` and `F7`. A long sequence must fit the firmware’s 2,047-byte command line. [Web MIDI specification](https://www.w3.org/TR/webmidi/#obtaining-access-to-midi-devices)

### Back up or restore a setup

1. With the pedal in [USB Setup](#usb-setup), choose **Open setup → Choose setup folder** in the editor and select `OPENCP`. You can also open a copy of that folder or choose a complete setup ZIP. The `OPENCP.ID` marker identifies an Open Captain setup.
2. Choose **Download original backup** to save the setup files byte for byte. The ZIP includes preset pages, Time Engine recordings, expression calibration, and global menu settings, including the EXP/SW jack modes. Since 0.2.30 the last-page history lives in its own flash sector outside the drive, so backups do not carry it. The capacity marker stays on its own drive. Choose **Download edited backup** to include changes from the editor. Closing a page leaves its original file in the backup. Moving a page to a new slot moves its file in the edited backup.
3. To restore, open the backup and choose **Compare restore destination**. Select the destination's `OPENCP` drive. The preview lists each file to add, replace, or remove and counts files that already match. **Back up destination** saves the destination before you apply the changes.
4. Review the preview and remove only the listed files if you want the destination to match the backup. This includes any older calibration slot or global setting that is absent from the backup. Extract **Download restore files**, then copy the individual files into their matching locations on `OPENCP`. Leave the `supersetup` and `timeengine` folders in place. Eject the drive and hold **E** to apply the setup. Resuming from USB Setup tries the previously active page first.

All file handling runs locally in the browser. Restore ZIPs contain only additions and replacements. The browser reads the source and destination and leaves file copying and removal to you. If your browser cannot open a compressed ZIP, extract it and choose its setup folder. Leave enough free space on the destination for the files and filesystem overhead. The RAM trial drive is smaller than the installed firmware's drive.

### Apply preset edits to the pedal

1. Enter [USB Setup](#usb-setup) and wait for `OPENCP` to mount. Open or create the presets you want to install in the editor.
2. Select **Apply to OPENCP → Choose OPENCP drive** and grant write access to `OPENCP`. The preview lists the page files that will be added or replaced.
3. Select **Back up and apply**. Save `open-captain-before-apply.zip` on your computer. The editor saves the backup, checks the drive against the preview, writes the changed pages, and reads them back to verify them. When it finishes, eject `OPENCP` and use the pedal's resume switch.

Apply adds or replaces preset pages. If you moved a page to a different slot, remove its old file separately. The editor checks the prospective setup against the drive's usable space, counting whole 512-byte clusters and folder entries. For older drives, choose 64 KiB for a RAM trial or 512 KiB for an installed build. If a write is interrupted, choose the drive again to preview the remaining changes. If your browser or operating system restricts writing to the drive, download the pages and copy them manually. [Browser directory access](https://developer.chrome.com/docs/capabilities/web-apis/file-system-access#opening_a_directory_and_enumerating_its_contents)

### Keyboard number keys

In a switch command, use `[HID][send][1][END]` or `[HID][send]['1'][END]` for the main keyboard's **1** key. Both forms work for **0–9** with `send`, `press`, and `release`. Use `[HID][send][ctrl][1][END]` for a shortcut or `[HID][send][PN_1][END]` for the numeric keypad.

Use separate `send` commands to enter digits in order. For example, `[HID][send][1][END] [HID][send][0][END]` enters **10**.

## Rotary menu

**Press the rotary knob down** to open **Menu**. Turn one notch per step to highlight an item, then press the knob to open it. Press **E** (**D** on Lite 8) to go back while browsing the menu. The flash build includes **Wireless MIDI** alongside **Page Picker**, **Exp Calibration**, **USB Setup**, **MIDI Clock**, **Tap LED**, and **Track Start**. **Unsaved Take** appears while a [take waits to be saved](#save-a-take-while-using-midi-clock), and EXP/SW adds **CH1 Jack** and **CH2 Jack**.

On the Mini 6 and Nano 4 RAM trials, hold **B** on the built-in pages to open the menu. Tap **1** or **2** to move, **A** to select, and **B** to go back. See the [RAM trial controls](recovery.md#mini-6-and-nano-4-controls) for custom presets.

On the Lite 8 RAM trial, **D** replaces **E**. See the [Lite 8 controls](recovery.md#lite-8-controls). For Duo and One, see the [KEY0 menu controls and LCD labels](recovery.md#duo-and-one-controls). For EXP/SW, see the [encoder menu and jack modes](recovery.md#expsw-controls).

If you use the knob press to send the configured MIDI toggle, set `encoder_press = [midi]` in `[GlobalSetup]`, or choose **MIDI toggle** under **MIDI settings → Knob press**. Choose **Menu** to restore menu access. The setting for **Menu** is `encoder_press = [page_picker]`, so existing presets keep working. Turning the knob during performance still sends the configured encoder CC.

### Page Picker

Turn the knob to preview installed pages by name and press it to load the selection. The picker skips empty slots and wraps through the pages. A file that fails preset validation appears as **Invalid page** and cannot be selected.

You can also assign `[page_picker]` to a switch gesture. In the editor, select a switch and **Hold** under **Gesture**, then add **+ Page picker**. Put any short action for that switch on **Short release** to keep it separate from the hold.

```text
[key5]
long1_name = [Pages]
long1 = [page_picker]
```

Under `[GlobalSetup]`, set `page_load_cc = [channel][CC][value]` on each destination page, or use **Page load CC** under the editor's **MIDI settings**. A successfully loaded page sends this optional message at startup and on page changes. USB also sends it when its MIDI interface reconnects. Previewing, canceling, and selecting the current page leave the host state alone.

The [Scene](/examples/page-picker/page0.txt) and [Stomp](/examples/page-picker/page1.txt) examples use channel 1, CC102, with values `0` and `1` respectively. To migrate an existing pair that sends CC102 in the navigation command, move that notification to the destination page's `page_load_cc` setting. Keep the existing `[preset]` command for footswitch navigation.

### Load a page from the host

External control loads a page with CC20, using the value as the page number. For a host whose buttons only send fixed values such as 0 and 127, set `page_select_cc = [channel][first CC]` under `[GlobalSetup]`, or use **Page select CCs** in the editor. The first CC loads page 0, the next loads page 1, and so on, with any value above 0. With `page_select_cc = [1][64]`, CC67 loads page 3. A CC whose page has no file is ignored and can still pass through MIDI thru. The setting works without `externalmidicontrol`, and switch feedback on the same CC takes precedence. Add it to every page the host should be able to leave.

### USB Setup

1. Select **Menu → USB Setup** and wait for `OPENCP` to mount. SuperMode pauses and the USB MIDI and HID ports disconnect. Stop any active, queued, or armed Time Engine track and save or discard any pending take before opening setup.
2. Copy, update, or remove files on the drive, then eject `OPENCP` using the computer's eject control.
3. When the pedal shows **Drive ejected**, hold **E** for about one second. If E was already pressed, release it first. Open Captain reloads the presets and USB reconnects in MIDI and HID mode.

The previously active page is reloaded when possible. If that preset was removed or is invalid, the pedal loads another playable page and shows **Page N line M error** for a rejected line, or **Check setup files** when the file is missing or unreadable. The RAM trial keeps changes and calibration in memory until a full power cycle. For the persistent firmware, holding **1** at power-on also opens USB Setup, including for presets with `encoder_press = [midi]`.

### MIDI Clock

Choose **Menu → MIDI Clock**, turn to pick a mode, then press the knob to apply it. Press **E** to cancel. The mode applies to every preset and is stored on the setup drive. The RAM trial retains it until power-off. Without a setup drive, the choice applies for the current session.

| Mode | Behavior |
| --- | --- |
| **Off** | Default. Local tap tempo and each preset's existing MIDI thru behavior apply. |
| **Send USB**, **Send DIN**, **Send USB + DIN** | Send MIDI Timing Clock at 24 pulses per quarter note on the selected outputs. Starts at 120 BPM until you tap a tempo, or uses the tempo already tapped in this session. Valid taps update tempo, and page changes keep the clock running. |
| **Follow USB**, **Follow DIN** | Display the tempo from the selected input and pulse any tap LEDs with it. The display shows the input and waits for clock again if pulses stop. Start aligns the beat indicator. The selected input can also forward clock through the page's existing MIDI thru setting. |

Local tap CC assignments still work in every mode. In Follow mode, the incoming clock sets the displayed tempo. Automatic clock output sends timing pulses only. Start, Continue, and Stop can still be assigned as separate MIDI commands. [MIDI Association real-time messages](https://midi.org/summary-of-midi-1-0-messages)

On Gold or Blue with **Wireless MIDI** enabled, the DIN clock choices become **Send Wireless**, **Send USB + Wireless**, and **Follow Wireless**. The setting keeps using the selected DIN or wireless route when you switch between them. Follow mode waits for clock on the newly selected input.

While sending clock, Open Captain defers routine last-page writes to avoid a flash erase during page changes. Enter USB Setup or leave Send mode to save the latest page before powering off. USB Setup pauses clock until you return to play.

### Start Time Engine playback on a beat

Choose **Menu → Track Start → Next beat** and press the knob to apply it across all presets. **Immediate** is the default. With MIDI Clock set to **Off**, a track starts immediately in either setting. The setting saves to `SETTINGS.BIN` on the setup drive, with the other menu settings.

In **Send**, playback starts on the next beat of the outgoing clock. In **Follow**, it uses the selected input and waits if the source goes silent. The first pulse after MIDI Start sets the beat, then each beat spans 24 pulses. When a source sends only timing pulses, its first pulse sets the phase. The display shows when a track is queued. Use the Time Engine Stop action or external control CC17 with value 127 to cancel. Changing the clock mode or track start setting also cancels a queued launch.

After launch, the track plays at its recorded millisecond offsets. Tempo changes affect subsequent launches. Recording starts immediately and still uses the existing track format. A track holds up to 511 messages on the installed firmware and 127 in the RAM trial. Messages longer than three bytes, such as SysEx, share 4 KiB of space on the installed firmware and 1 KiB in the RAM trial. A recording that reaches either limit stops and saves, and the display shows **Track full: saved**. A track file over either limit does not play.

The [example preset](/examples/time-engine-sync/supersetup/page0.txt) uses **1** to play [track 1](/examples/time-engine-sync/timeengine/timetrack1.txt), **2** to stop, **3** to arm loop recording, **A** to play a note, **B** for free recording, and **E** for tap tempo. Copy the track to `OPENCP/timeengine/timetrack1.txt` and the page to a free `OPENCP/supersetup/pageN.txt` slot. If track 1 is occupied, use a free track number and update the filename and each `[timeengine][1]` command. In Immediate and Next beat modes, the track sends CC80 with value 127 on channel 15 at launch and value 0 after 250 ms.

### Loop a Time Engine track

1. Set **Menu → MIDI Clock** to a **Send** or **Follow** mode. In **Menu → Track Start**, choose **Loop 1 bar**, **Loop 2 bars**, or **Loop 4 bars**. The choices appear as **L-1**, **L-2**, and **L-4** on Duo and One.
2. Press **3** to arm recording with the example preset. It begins at the next downbeat and ends after the selected number of bars. The **A** switch sends a note while held. Press **2** to cancel an unfinished take. A clock interruption during recording or a take with no messages leaves the previous recording intact. To record without a fixed length, press **B** to start and **2** to finish. When sending clock, [save the finished take](#save-a-take-while-using-midi-clock) before playback.
3. Press **1** to queue playback on the next bar. The recording's full duration, including silence before you stop, is fitted to the selected number of four-beat bars. MIDI clock drives the events throughout playback, so they stay in time as the tempo changes. Press **2** to stop the loop and release any notes it is still holding.

In Follow mode, MIDI Start sets the downbeat. MIDI Stop or clock loss pauses the loop and releases held notes. It starts again at the next downbeat after Continue or when a clock source resumes. With a source that only sends timing pulses, the first pulse sets the downbeat. Immediate and Next beat can still use stock tracks that contain only references to footswitch actions. Loop mode uses recorded MIDI messages.

Assign `[timeengine][record_loop]` to arm a fixed-length recording in your own preset. The take captures MIDI generated by the pedal at the current clock pulse, including footswitch and expression messages. It uses the regular Time Engine track format. Keep `[timeengine][record]` for free recording.

### Save a take while using MIDI Clock

When the pedal is sending MIDI Clock, finished free recordings and fixed-length loops stay in memory. The display shows **TRACK n UNSAVED** (or **UnS** on a segmented display). You can keep using switches and changing presets while clock continues.

To save, switch **MIDI Clock** to **Off**, **Follow USB**, or **Follow DIN** when you can interrupt the pedal's clock. Then open **Menu → Unsaved Take → Save**. A failed save keeps the take available to retry. Choose **Discard** from the same menu to keep the previous saved track. The pedal holds one unsaved take. Save or discard it before playing, recording, selecting another track, or entering USB Setup. Powering off clears an unsaved take.

### Wireless MIDI

On Gold or Blue, choose **Menu → Wireless MIDI → On** to send and receive through the built-in radio. **RF** indicates that the radio route is selected. Choose **Off** to return to DIN. USB MIDI remains available in both modes.

The installed firmware saves your choice in `SETTINGS.BIN` on the setup drive. Wireless defaults to **Off** and stays off on STD setups unless enabled in the menu or restored from a backup. The active preset supplies `wireless_id` and `wireless_db`. An imported `wireless_2.4g` setting leaves the route choice to the menu. See the [MIDI Mate pairing and verification steps](gold-radio.md).

## Outgoing MIDI on the display

For three seconds, a small line below the main readout shows the last MIDI message generated by a footswitch action or a page change. For example, **CC74 127 / CH 1** means controller 74 sent value 127 on channel 1. Program Changes show the transmitted 0–127 program number. Longer SysEx messages show the byte count and the first three bytes. Use the editor’s MIDI monitor to see every message in a sequence and its full bytes. Expression movement, encoder CCs, and MIDI thru traffic leave the line alone.

### Background image

Color displays can show an image behind the main screen. Save a 240 × 240 uncompressed BMP with 16 or 256 colors as `BACKGROUND.BMP` in the top folder of `OPENCP`, then eject the drive. The image applies to every page, and the menu, tuner, and setup screens keep their plain background. Dark, low-contrast images keep the text readable. To go back, delete the file. An image in another size or format is ignored.

[ImageMagick](https://imagemagick.org/) can convert any picture:

```sh
magick picture.png -resize 240x240^ -gravity center -extent 240x240 -alpha off -colors 16 -type Palette -compress none BMP3:BACKGROUND.BMP
```

A 16-color image takes 29 KB of the drive and a 256-color image takes 59 KB. The RAM trial's drive is 64 KB, so use 16 colors there. Setup backups from the editor include the file.

### MIDI history

Set `display_midi_log = [on]` under `[GlobalSetup]`, or **MIDI history on the display** in the editor, to replace the large readout with the last five messages. `>` marks messages the pedal sent, including expression and tracks, and `<` marks messages it received. Clock and other real-time messages are left out. The program or action name moves to a small line above the list, and a page change clears the list. This needs a color display.

## Display and expression

These settings belong under `[GlobalSetup]` and apply per page.

```text
display_theme = [classic]
display_mode = [auto]
display_expression = [on]
display_battery = [off]
debug_power = [off]
```

Choose `[amber]` for gold accents or `[classic]` for blue-green accents. The palette also applies to the tuner. The header shows the page name. In `[auto]` mode, the center shows the last named action on a Control Change page, or a program number on a page with Program Change assignments or Kemper Player enabled. An action page waits for the first named action. When the Profiler Player sends a rig name, it takes precedence over the action label. Set `display_mode = [action]` or `[program]` to choose explicitly. Program formatting follows `display_number_ABC` and `display_bank_offset`.

Set `display_battery = [on]` for a battery icon in the lower left. The fill follows the sensed voltage from 2.0 to 3.0 V. In a charging trial build, a lightning bolt indicates that the charger output is enabled. Independently enable `debug_power` to show the GP26 and GP29 voltage estimates, or use **Power readings (debug)** in the editor.

The expression meter appears after a detected pedal moves and follows its position from 0–100%. When the displayed input is detected as unplugged, the meter returns to the other pedal if it has a position, or disappears. Inputs detected as open are excluded from expression MIDI. Set `display_expression = [off]` to hide the meter while retaining expression MIDI output. The assignments below send expression through CC11 and volume through CC7, both on channel 1. The min and max define the outgoing CC range. Swapping them reverses the CC without reversing the position meter.

```text
exp1_CH = [1]
exp1_CC = [11]
exp1_min = [0]
exp1_max = [127]
exp2_CH = [1]
exp2_CC = [7]
exp2_min = [0]
exp2_max = [127]
```

### Expression pickup, curves, and endpoint actions

Under **Expression pedals** in the editor, turn on **Pickup** for an input to avoid a jump when the pedal and the rig are at different positions. Open Captain uses the latest matching CC it received or sent this session. The screen says **MOVE TO HEEL** or **MOVE TO TOE** until the pedal reaches or crosses that value. With no match, the pedal responds immediately. Pickup is off by default and resets when the page or expression mapping changes. The position meter always shows the physical pedal position.

**Slower near heel** gives finer control near heel down. **Faster near heel** makes more of the change early in the sweep. **Linear** is the default. Heel and toe commands use the same syntax as footswitch commands. They run once per entry into that endpoint, after the pedal has moved away far enough to rearm. They are independent of pickup and stay quiet on the first reading after connection.

```text
exp1_pickup = [on]
exp1_curve = [slow]
exp1_heel = [1][CC][43][0]
exp1_toe = [1][CC][43][127]
```

### Calibrate an expression pedal

1. Plug the pedal into **EXP 1** or **EXP 2**. In SuperMode, press the rotary knob to open **Menu**, turn to **Exp Calibration**, and press the knob to open it. The wizard pauses expression MIDI and uses the footswitches for calibration until you return to the preset.
2. Press **1** for EXP 1 or **2** for EXP 2. Set the pedal fully heel-down, hold it still, and press **A**. Set it fully toe-down and press **A** again. If the screen asks you to hold still or shows **Range too small**, settle the pedal or move farther before capturing again.
3. When you see **SAVED**, press **A** to calibrate the other input or **E** to play. To cancel a capture, press **E** before saving. To restore the default range, select an already calibrated input, press **B** on the heel screen, then press **A** to confirm.

Calibration applies to the physical input across all presets. Heel reads 0% and toe reads 100% regardless of pedal polarity. Each preset maps that travel through its own CC range. An uncalibrated input uses the default range.

For direct access, hold **footswitch 2 + encoder push** while powering on. Release both when **Expression setup** appears. In the RAM trial, you can also eject `OPENCP` and hold the same controls for about one second from the setup screen.

The installed firmware needs an initialized `OPENCP` drive to save calibration across power cycles. Include both `EXPCAL0.BIN` and `EXPCAL1.BIN`, when present, in your setup-drive backup. The RAM trial retains captures for the current session.

## Tap tempo

Add `ledmode = [tap]` to a tap switch section. The first tap starts timing. The second shows BPM and starts the LED pulse when the taps are 120 ms to 3 seconds apart. A tap assigned to short release is counted on short release, so a long hold for a separate action such as tuner does not count as a tap.

Choose **Menu → Tap LED** to set the tap ring between beats. **Dim** is the default and keeps the ring visible. **Off** makes the ring dark between beats. Press the knob to apply. The choice applies to all tap rings and is saved on the setup drive when available.

The ring pulses at the page's configured brightness on the beat. The bright part lasts one fifth of the beat, with a minimum of 25 ms and a maximum of 100 ms. This timing applies to local tap tempo and MIDI Clock Send and Follow modes.

```text
[keyE]
ledmode = [tap]
ledcolor0 = [0xD7791C]
ledcolor1 = [0xD7791C]
short_up1_name = [Tap tempo]
short_up1 = [1][CC][80][127]
```

Use the CC number your gear expects. For the existing Scene/Stomp setup, add or change only `ledmode = [tap]` under `[keyE]` on each page to retain your tap and tuner commands. The [Tempo example](/examples/tap-tempo/page0.txt) has a fixed tap pulse on **E** and a separate `autotap` assignment on **A**. The latter scales the measured BPM into a CC value between 0 and 127 using `tapcountMIN` and `tapcountMAX`.

## Bidirectional MIDI and SysEx

Use the [MIDI quick reference](midi-reference.md) for switch IDs, incoming CC values, and copyable SysEx messages.

| Use | Behavior |
| --- | --- |
| Send | Switch actions and expression assignments send to USB MIDI and the DIN output. A switch can send CC, Program Change, notes, SysEx, and other supported commands. |
| Receive | USB and DIN each have their own input parser. With `externalmidicontrol = [on]`, the pedal accepts the [control CCs and LED RGB requests](#external-midi-control). Kemper Player pages also interpret Player feedback. |
| Forward | With `midithrough = [on]`, other incoming messages travel from USB to DIN or DIN to USB. The controller consumes matching local control and feedback messages. Leave thru off when a host already echoes between those ports to avoid a loop. `[all]` also repeats DIN IN on DIN OUT, for [chained pedals](#chain-pedals-over-din). |

Program Change and Control Change messages received on either port also update the pedal's own state. `value_inc`, `value_dec`, `bank_inc`, `bank_dec`, and `autoN` continue from the program or value the host or rig last reported, and a `[CCT]` toggle treats values of 64 and up as on. Messages used by external control or host display text are left out. A Program Change carries 0–127, so a page with a higher `pc_bank_select` keeps its current group of 128.

To send SysEx, put each seven-bit payload byte in brackets. Use decimal or `0x` hex notation. The command adds `F0` and `F7`; `[END]` terminates the assignment. A switch can send up to 64 bytes per complete message, including those two delimiters.

```text
short_dw1 = [SysEx][0x7E][0x7F][0x06][0x01][END]
```

That assignment sends the universal Identity Request `F0 7E 7F 06 01 F7`. The [MIDI feedback example](/examples/midi-feedback/page0.txt) has the request on **1** and a CC test on **2**. With thru enabled, a DIN device's reply can reach the host over USB. Thru has no length limit, so patch dumps pass between a computer and a device. While a long message passes to a port, the pedal's own messages for that port wait until it ends, and clock keeps running. A dump of 4 KB takes about 1.3 seconds over DIN. A message whose sender stops for a second is closed, and [MIDI diagnostics](#midi-diagnostics) counts it. [MIDI Association Universal SysEx table](https://midi.org/midi-1-0-universal-system-exclusive-messages)

### Chain pedals over DIN

`midithrough = [on]` moves messages between USB and DIN only. Set `midithrough = [all]` to also repeat what arrives on DIN IN at DIN OUT, so every pedal in a chain sees the host's messages.

1. Connect the first pedal to the host over USB and set it to `[on]`.
2. Connect each DIN OUT to the next pedal's DIN IN and set those pedals to `[all]`. Leave their USB ports disconnected from the host.
3. To send the later pedals' messages back to the host, connect the last DIN OUT to the first pedal's DIN IN.

A closed chain also returns the host's own messages to it. The first pedal must stay on `[on]` when the chain is closed. A ring where every pedal uses `[all]` repeats each message forever, and so does a host that echoes the first pedal's messages back to it. Pedals consume the external control CCs and LED SysEx that they act on, so give each pedal its own `externalmidicontrolch`, and use switch feedback, which always passes through, for shared LED states. With Wireless MIDI on, `[all]` behaves like `[on]`.

### External MIDI control

External MIDI control uses CCs 1–10 for gestures, 16–19 for Time Engine, 20 for direct page selection, and 21–30 for cycle steps. Incoming CCs are filtered on `externalmidicontrolch`.

PaintAudio RGB SysEx is channel-less. For example, send this message to set the three LEDs under **E** to amber.

```text
F0 00 04 10 0A 7F 50 00 7F 50 00 7F 50 00 F7
```

The message starts with the PaintAudio manufacturer ID `00 04 10`, then switch number 10 and three seven-bit red, green, and blue triplets. The firmware scales the decoded RGB levels by page brightness. The setting is volatile. See §11.5 of the English command specification in the factory archive. [PaintAudio firmware downloads](https://paintaudio.com/pages/surports)

### Preselect a Program Change bank

By default `[PC][bank_inc]` and `[bank_dec]` send the new program right away. Set `pc_bank_preselect = [on]` under `[GlobalSetup]`, or **Preselect PC banks** in the editor, to browse banks silently as stock FW 5.x does. The display shows the bank you are moving to, and pressing a switch with `[PC][autoN]` sends that slot in the new bank. Any other Program Change, sent or received on the same channel, or a page change cancels the preselected bank. It has no timeout.

```text
[GlobalSetup]
group_number = [5]
pc_bank_preselect = [on]

[key1]
short_up1 = [1][PC][auto0][-]

[keyA]
short_up1 = [1][PC][bank_dec][-]

[keyB]
short_up1 = [1][PC][bank_inc][-]
```

### Exclusive scene groups

Set the **LED mode** of your scene switches to the same **Scene group**. Selecting one switch deselects the others in that group. Independent stomps retain their states. A scene is selected on press, or on short release when only `short_upN` is assigned. Hold and long release leave the selection alone, so a scene switch can carry a tuner or panic on hold. Turn off **Dim unselected scenes** to extinguish the other rings. There are six independent groups, written as `ledmode = [select]` or `[select1]` through `[select5]` in a preset. The page-wide dim option is `ledselectlowlight = [off]`.

When a modeler restores each scene's effects on its own, add `ledreset = [select1]` to a stomp, naming the scene group. A change of scene in that group returns the stomp to step 1 with its idle color and sets its `[CCT]` toggles to off. The reset sends no MIDI, and selecting the current scene again leaves stomps alone. Feedback that arrives with or after the scene still sets the ring. In the editor, use **Reset on scene change**.

### Incoming MIDI feedback for a switch

Under **Incoming MIDI feedback** for a switch, choose **Control Change** or **Program Change**. A matching message from USB or the active DIN/wireless input uses the switch's first cycle color. The off value uses its idle color, and scene groups apply their dim or off setting. A PC mapping deselects the switch on other program numbers on that channel. A CC mapping responds to its configured off and on values. For two-step switches, feedback sets step 2 as the next action when on and step 1 when off.

```text
[key1]
ledmode = [select]
feedback = [PC][1][0]

[keyA]
feedback = [CC][1][27][0][127]
```

These mappings update the pedal without executing the switch's commands. They work independently of the stock external-control setting. On the same channel and CC number, a matching feedback value takes precedence over a stock gesture. MIDI thru still forwards the feedback when enabled. Use the Monitor to send the mapped CC or PC and check the rings. The [Stage example](/examples/supersetup/page0.txt) has two scenes and a delay stomp configured for feedback.

To synchronize a cycle, choose **Control Change by step** or **Program Change by step**. Set up the cycle steps first, then enter one unique incoming value per mapped step. A matching message shows that step's color and makes the next press run the following step, wrapping at the end. A dash skips a step and unmatched values leave the switch as it is. If a switch is held, its release still runs the action for the original press.

```text
[keyA]
keytimes = [3]
feedback = [CCSteps][1][27][0][64][127]

[keyB]
keytimes = [3]
feedback = [PCSteps][1][0][-][2]
```

When a host reports related states on separate messages, add `feedback2` through `feedback4`. Each takes one `[CC]` or `[PC]` on/off mapping, and `feedbackN` shows `ledcolorN` while it is on. The highest-numbered source that is on wins, and the ring falls back to the next one when it turns off. Colors above `keytimes` are allowed and leave the next press alone. In the editor, use **More feedback sources**.

```text
[key1]
feedback = [CC][1][21][0][127]
feedback2 = [CC][1][22][0][127]
feedback3 = [CC][1][23][0][127]
ledcolor1 = [0xFF0000]
ledcolor2 = [0x00FF00]
ledcolor3 = [0xFFFFFF]
```

In the Preset Editor, run the [simulator](#simulate-a-preset), enter a message such as `B0 1B 40` under **Incoming CC or PC**, and send it to the simulator. Switch A shows the second step's color and its next press runs step 3.

### Light a ring while a switch is held

Set `ledmode = [momentary]` to show `ledcolor1` only while the switch is held and `ledcolor0` after release. `[momentary_inverse]` does the opposite: the ring is lit until you press. In the editor these are **Lit while held** and **Lit until pressed**. They follow the press itself, including gestures from [external MIDI control](#external-midi-control), so incoming switch feedback does not change these rings. RGB SysEx still does until the next press.

```text
[key1]
ledmode = [momentary]
ledcolor0 = [0x000000]
ledcolor1 = [0xFF3030]
short_dw1 = [1][CC][33][127]
short_up1 = [1][CC][33][0]
```

### Ring animations

Set `ledanimN` to animate a ring while it shows `ledcolorN`. `[flash]` blinks the ring and `[spin]` moves one bright LED around it. Both take 500 ms per cycle unless you add a period from 100 to 5000 ms, or `[beat]` to follow MIDI Clock or the tapped tempo. `[beat]` uses 500 ms until there is a tempo. `[off]` keeps the ring steady. In the editor, use **LED colors → Idle animation** and **Step animation**.

Combine the animation with step feedback to let a host choose the state. This looper switch is dim blue when idle, blinks red while recording, and is solid green while playing.

```text
[key1]
keytimes = [3]
feedback = [CCSteps][1][27][0][64][127]
ledcolor1 = [0x000030]
ledcolor2 = [0xFF0000]
ledanim2 = [flash][400]
ledcolor3 = [0x00FF00]
```

Unselected scenes stay steady, and an RGB SysEx color replaces the animation.

### Let the host own a ring

By default a press shows the next state right away and incoming feedback corrects it. Set `ledcontrol = [host]`, or **LED control → Host only** in the editor, when the host decides what a press does, such as a looper where the same switch records, plays, or overdubs. Presses still run their commands and advance the cycle, but only feedback, RGB SysEx, and the [cycle-step CCs](#external-midi-control) change the ring and the selected scene. Use the setting on every switch of a scene group. `[local]` is the default.

```text
[key1]
keytimes = [3]
ledcontrol = [host]
feedback = [CCSteps][1][27][0][64][127]
```

### Show short and long toggles on one ring

A switch can run one toggle on a short press and another on hold. Set `ledgesture` to one entry per LED, `[short]` or `[long]`, and each LED shows whether that gesture's `[CCT]` toggle is on. On uses `ledcolor1` and off uses `ledcolor0`, and both take three values, so every LED has its own pair of colors.

```text
[key1]
ledgesture = [short][short][long]
ledcolor0 = [0x001800][0x001800][0x180000]
ledcolor1 = [0x00FF00][0x00FF00][0xFF0000]
short_up1 = [1][CCT][20][127]
long1 = [1][CCT][21][127]
```

The first `[CCT]` in the press or release commands belongs to `[short]`, and the first in the hold or long-release commands belongs to `[long]`. A CC received for either toggle updates its LEDs, so a host can report both effects without a `feedback` line. The setting does not apply to scene groups. In the editor, use **LED colors → LEDs show**.

### MIDI panic

Assign `[panic]` as the first command of a hold gesture, or use **+ MIDI panic** in the editor. It cancels queued commands and stops the Time Engine, then sends Sustain Off and All Notes Off on all 16 channels over USB and the selected DIN/wireless route. A finished unsaved take remains in memory. The [Stage example](/examples/supersetup/page0.txt) has panic on a hold of **D**.

The transport queues reserve space for note and sustain releases and for the full panic sequence. Messages already queued keep their order, including SysEx or Note On messages that precede a release. Use [MIDI diagnostics](#midi-diagnostics) to check for traffic dropped under sustained load.

### MIDI diagnostics

In the [MIDI Monitor](/monitor/), select the pedal's USB MIDI input and output, enable **Include SysEx**, and choose **Open Captain MIDI diagnostics**. The reply in Activity shows USB output messages dropped, DIN or wireless output messages dropped, UART receive overrun events, the longest interval between performance-loop polls in microseconds, switch commands dropped from a full queue, and long SysEx messages cut short. The first four accumulate from power-on. The last two reset after USB Setup. The poll interval helps locate stalls, and a MIDI capture measures clock timing on the wire.

### Host display text

Set `display_text_ch = [1]` under `[GlobalSetup]`, or choose **Host text channel** in the editor. Use **Host display text** in the MIDI Monitor to send a song, scene, or preset label to a Captain with a color screen. The label appears in the main readout or underneath the program number. Send blank text to clear it. Changing presets clears the label, and channel `0` disables the feature.

Hosts send the label as a sequence of MIDI CCs on the configured channel. Select NRPN with **CC99 = 79** and **CC98 = 67**, send **CC6 = 2** to begin, then send each character as a printable ASCII value in **CC6**. Commit with **CC6 = 1** and deselect with **CC99 = 127**, **CC98 = 127**. A complete label can hold 31 characters. The example below displays `A` on channel 1. With MIDI thru enabled, the NRPN selection messages can pass through and the label's Data Entry messages are consumed locally. [MIDI Control Change messages](https://midi.org/midi-1-0-control-change-messages)

```text
B0 63 4F  B0 62 43  B0 06 02  B0 06 41  B0 06 01  B0 63 7F  B0 62 7F
```

### USB MIDI monitor

1. Boot the pedal into SuperMode and connect it over USB. Open the [MIDI Monitor](/monitor/) in a Web MIDI browser such as desktop Chrome or Edge. The editor and monitor handle local files and MIDI messages in your browser. [Web MIDI permissions in Chrome](https://developer.chrome.com/blog/web-midi-permission-prompt)
2. Click **Connect MIDI** and grant browser permission. Select the pedal under **Listen from**, then press a switch. Activity shows the message, raw hex and a timestamp relative to when you opened the tab. If available, port changes appear as connected and disconnected events. USB Setup exposes the drive. Use SuperMode for USB MIDI.
3. Select the pedal under **Send to**. Use **Switch LED test** with **Include SysEx** enabled to **Send color** or **Turn off**. **Switch gesture** sends a press, hold, or release and lets you see any MIDI assigned to it in Activity. These tests use the loaded preset with `externalmidicontrol = [on]`. Set the preset's external-control channel for gestures. The LED SysEx has no channel.
4. For manual messages, choose **Control Change** or **Program Change** with a channel from 1–16 and wire values from 0–127. **SysEx (hex)** sends one complete message, including `F0` and `F7`, up to 64 bytes. For example, use `F0 7E 7F 06 01 F7` to send an Identity Request to a device that supports it.

**Pause input** keeps the current log while you inspect it. Clock and active sensing are hidden by default. Incoming messages longer than 256 bytes show the first 256 bytes and the length of the remainder.

Filter the activity by port, channel, or message type. **Export JSON** saves the matching events in the current 250-event log with timestamps, port names, and raw hex. The export includes up to 8,192 bytes per message and flags larger messages as truncated.

The Monitor’s **MIDI Clock** section measures the selected input's tempo even when clock is hidden from Activity. Select an output and an **Outgoing BPM**, then choose **Start** or **Continue** to send the corresponding transport command followed by timing pulses. Change BPM during a run to test how the pedal follows. **Stop** ends the pulses and sends MIDI Stop. Keep the tab visible while sending. [Web MIDI output scheduling](https://www.w3.org/TR/webmidi/#midioutput)

Choose a **Captain model** to see its available switch targets. **Test switch** in the preset editor carries the model, switch, external-control channel, and uniform ring color when available. **Tap tempo** sends two switch gestures separated by the interval for the target BPM. Select a switch with `ledmode = [tap]` and use the gesture it tracks, typically **Press** or **Short release**. The pedal shows the measured BPM. The [Tempo example](/examples/tap-tempo/page0.txt) is ready to test on **E** on the 10s, using **Press** and external-control channel 16.

## Kemper Profiler Player

Copy the [Kemper Player example](/examples/kemper-player/page0.txt) to a free `supersetup/pageN.txt` slot. The `kemper_player = [on]` setting enables bidirectional Player feedback for that page. The example uses MIDI channel 1 and maps **1–5** to five slots, **A/B** to banks, **C/E** to effects, and **D** to tap tempo or tuner. Connect both MIDI directions for rig names, effect states, and tuner feedback.
