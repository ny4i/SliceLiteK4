# Desktop screen preview

Open `index.html` in Chrome, Edge or Firefox for sample data. The sample
preview needs no server, account, network connection or credentials.

For live K4 data, compile `k4_client.cpp` and run the local Bun server as
described in the [main README](../README.md). Enter the K4's IPv4 address.
The radio must be reachable on TCP port 9200.

Use the four screen buttons, the Left/Right arrow keys, or the mouse wheel over
the display to change screens. In Sample data mode, select a radio state and
drag the meter sliders. The S-meter peak holds for one second. Sample data
includes supply voltage, PA temperature, and LPA temperature; live mode reads
those values from K4 CAT reports.

This preview reproduces the 360×360 layout in a browser. Live mode uses the
same CAT decoder as firmware, but it does not execute the Arduino sketch or
prove that the physical display and inputs work.
See [the architecture note](../ARCHITECTURE.md) for the connection between
the preview and the firmware.
