# Gold radio bench trial

This trial is for the ten-switch Gold MIDI Captain with a built-in 2.4 GHz radio. Use the stock firmware on the MIDI Mate. Confirm that the pair works in both directions with stock FW5 on the Captain before flashing the trial. Write down the working pairing ID and the Mate's firmware version. [PaintAudio MIDI Mate](https://paintaudio.com/products/paintaudio-wireless-midi-adapter-midi-mate)

1. Back up your settings and confirm you can reach `RPI-RP2`. Keep the matching stock UF2 and your backup handy. Copy `build-gold-radio/firmware/open_captain_gold_radio.uf2` to `RPI-RP2` yourself. This writes the trial to flash. Follow the [recovery guide](recovery.md) to enter BOOTSEL or restore stock.
2. Copy the [Gold Radio example](../examples/gold-radio/page0.txt) to a free `OPENCP/supersetup/pageN.txt` slot in USB Setup. Edit `wireless_id = [8]` if your stock pairing ID differs. Keep `wireless_db = [6]` for the first check. Eject `OPENCP`, hold **E**, and open that page. If MIDI Clock was enabled, turn it **Off** for this test.
3. Push the rotary knob and choose **Wireless MIDI → On**. The menu displays the active pairing ID. **RF** appears in the upper-right corner of the performance screen when the radio route is selected. Peer connection is verified by receiving MIDI at the far end.
4. In the [MIDI monitor](../editor/midi-monitor.html), select the **MIDI Mate** as the input. The Captain still has its own USB MIDI port. Switch **1** sends CC80 value 127 on channel 15. Switch **2** sends Program Change 12 on channel 15. For the reverse test, connect with **Include SysEx**, choose the **MIDI Mate** as the output, and use **Switch LED test** to change switch **1** to a distinct color.
5. Power-cycle the Mate and repeat both tests. Then select **Wireless MIDI → Off** and verify that **RF** disappears and that the same preset sends through the Captain's wired DIN output. A full power cycle of the Captain starts the trial with wireless **Off**.

The toggle applies across pages during the session. The active page supplies `wireless_id` and `wireless_db`. The menu selects the route even on imported pages with `wireless_2.4g` set. USB MIDI remains active with either route. The radio and DIN share the same UART. Use the USB options if you need MIDI Clock while the radio route is selected.

The trial enables the radio build option and leaves charging disabled. To build it locally, use the [normal persistent build flags](../README.md#build) and set `-B build-gold-radio -DCAPTAIN_ENABLE_RADIO=ON -DCAPTAIN_ENABLE_CHARGE=OFF`.
