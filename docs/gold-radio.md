# Wireless MIDI

The ten-switch Gold and Blue have a built-in wireless radio. Wireless defaults to **Off**. The installed firmware remembers your menu choice on the setup drive across reboots. [Device compatibility](compatibility.md)

1. Keep the stock firmware on your [PaintAudio MIDI Mate](https://paintaudio.com/products/paintaudio-wireless-midi-adapter-midi-mate).
2. In [USB Setup](supermode.md#usb-setup), copy the [Wireless MIDI example](../examples/gold-radio/page0.txt) to a free `OPENCP/supersetup/pageN.txt` slot. Set `wireless_id` to your MIDI Mate’s pairing ID. Eject `OPENCP`, hold **E**, and select the page with **Page Picker**.
3. Press the rotary knob and choose **Wireless MIDI → On**. **RF** on the display means the pedal is using its radio. To check the connection, select the MIDI Mate as the input in the [MIDI Monitor](../editor/midi-monitor.html) and press **1**. The example sends CC80, value 127, on channel 15.

Choose **Wireless MIDI → Off** to use DIN. USB MIDI stays available in either setting.
