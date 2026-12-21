---
title: Installation
---

The persistent build targets the **ten-switch PaintAudio MIDI Captain** Gold, Blue, and STD. For Lite 8, Mini 6, Nano 4, Duo, One, or EXP/SW, follow the [experimental RAM trial guide](recovery.md#build-a-ram-trial). See [Compatibility](compatibility.md) for testing status.

## Install or update

**Install firmware** in the [Preset Editor](/editor/) walks through these steps for your model. It tells stock firmware from Open Captain over USB or from the setup drive, saves a ZIP of the drive, and checks the version after the install. The manual steps for the 10s are below.

1. Download `open_captain_10s.uf2` from [GitHub Releases](https://github.com/Maikuh/open-captain/releases) when available, or [build it from source](https://github.com/Maikuh/open-captain/blob/main/README.md#build-from-source).
2. Back up the pedal's configuration. From stock FW5, keep the matching factory UF2 and a copy of its entire setup drive. From Open Captain, back up `OPENCP`.
3. Open the `RPI-RP2` boot drive. From stock FW5, hold **1** at power-on to mount the stock setup drive, then use the matching `MIDICAPTAINBOOT.HTML` in desktop Chrome or Edge. From Open Captain, power off fully and hold **footswitch 1 + rotary knob press** at power-on. Release the controls when `RPI-RP2` appears.
4. Copy `open_captain_10s.uf2` to `RPI-RP2` and let the pedal reboot.

If `RPI-RP2` doesn't appear, or you want a full flash backup before installing, [install with picotool](recovery.md#install-and-back-up-with-picotool) instead.

See [first-boot troubleshooting](recovery.md#check-the-first-boot-after-an-update) if the display shows **No setup drive**. The [recovery guide](recovery.md#restore-stock-after-a-persistent-installation) explains how to reinstall stock FW5.

## Load a preset

1. Pick an [example preset](examples.md) or create a page in the [Preset Editor](/editor/).
2. Press the rotary knob and choose **USB Setup**. Copy `pageN.txt` to `OPENCP/supersetup/`. Use a free slot between 0 and 99 to keep the pages already on your pedal.
3. Eject `OPENCP`, hold **E** to return to play, then choose the preset in **Menu → Page Picker**.

Open the [MIDI Monitor](/monitor/) in a Web MIDI browser such as desktop Chrome or Edge to check the messages sent over USB. For more options, see [SuperMode](supermode.md).
