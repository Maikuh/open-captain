# Wireless MIDI on Gold and Blue

The standard flash image supports the built-in 2.4 GHz radio on ten-switch Gold and Blue units. The STD lacks the module and should use **Wireless MIDI → Off**, the startup default. Use stock firmware on the MIDI Mate. When setting up a new pair, confirm both MIDI directions under stock FW5 and record the working pairing ID and the Mate's firmware version. [PaintAudio MIDI Mate](https://paintaudio.com/products/paintaudio-wireless-midi-adapter-midi-mate)

1. Back up your settings and keep the matching stock UF2. Follow the [recovery guide](recovery.md) to enter BOOTSEL, then copy `build-rp2040/firmware/open_captain.uf2` to `RPI-RP2`.
2. Copy the [Gold Radio example](../examples/gold-radio/page0.txt) to a free `OPENCP/supersetup/pageN.txt` slot in USB Setup. Edit `wireless_id = [8]` if your stock pairing ID differs. Keep `wireless_db = [6]` for the first check. Eject `OPENCP`, hold **E**, and open that page. If MIDI Clock was enabled, turn it **Off** for this test.
3. Push the rotary knob and choose **Wireless MIDI → On**. The menu displays the active pairing ID. **RF** appears in the upper-right corner of the performance screen when the radio route is selected. Peer connection is verified by receiving MIDI at the far end.
4. In the [MIDI monitor](../editor/midi-monitor.html), select the **MIDI Mate** as the input. The Captain still has its own USB MIDI port. Switch **1** sends CC80 value 127 on channel 15. Switch **2** sends Program Change 12 on channel 15. For the reverse test, connect with **Include SysEx**, choose the **MIDI Mate** as the output, and use **Switch LED test** to change switch **1** to a distinct color.
5. Power-cycle the Mate and repeat both tests. Then select **Wireless MIDI → Off** and verify that **RF** disappears and that the same preset sends through the Captain's wired DIN output. A full power cycle of the Captain starts with wireless **Off**.

The toggle applies across pages during the session. The active page supplies `wireless_id` and `wireless_db`. The menu selects the route even on imported pages with `wireless_2.4g` set. USB MIDI remains active with either route. The radio and DIN share the same UART. Use the USB options if you need MIDI Clock while the radio route is selected.

On STD, verify both DIN directions and USB MIDI with **Wireless MIDI → Off** after installing the same image. The RAM trial uses wired and USB MIDI.
