# Architecture

## K4 data path

`K4Protocol.h/.cpp` is the shared, portable wire decoder. It has no Arduino,
socket, display, or clock dependency. `accept()` validates one CAT response
and updates a `K4Reading`. `parseDiscovery()` validates a `k4:` or `k4z:` UDP
reply, including multiple adapter addresses. It prefers the sender address
when present. Invalid responses leave the reading unchanged.

On the ESP32, `K4.cpp` owns TCP port 9200 and UDP discovery on port 9100. It
probes with `findk4`, retries the CAT connection, requests per-client reports,
sends `PING;`, frames CAT responses at semicolons, and copies decoded values
into `K4Info k4`. CAT input is capped per loop pass so a burst of radio reports
cannot monopolize the display and setup server. A saved or default IP overrides
discovery; with no IP and exactly one K4 found, it selects that K4. Only the
Arduino loop updates `k4`.
`K4.cpp` is the only firmware module that sends CAT commands. The VFO interface
is inert in this read-only build.

The decoder tracks VFO A, VFO B, split state and transmit state. It selects
the displayed frequency from the active receive or transmit VFO.
It reads the main receiver's `SMH` dBm and `SM` bar reports. The `$` variants
belong to the sub receiver and are ignored. A main `SMH+000` with `SM0000`
is treated as zero S-meter bars, avoiding a false S9+73 display. The internal
S0 arc position uses a proxy dBm value; the visible label says `0 bars`.

`SliceOled.ino` owns startup, Wi-Fi state, inputs and redraw timing. It calls
`k4Loop()` and `setupLoop()`. `Setup.cpp` serves the local setup page and stores
Wi-Fi credentials and the radio IP in ESP32 flash. Optional, git-ignored
`secrets.h` supplies build-time defaults.

`UI.cpp` reads `K4Info` and draws the four screens into a full RGB565 `Canvas16`
buffer in PSRAM. It tracks meter decay and peak holds. `Display_ST77916.cpp`
sends complete frames to the Waveshare QSPI panel. `Knob.cpp` decodes the
encoder and `Touch.cpp` handles touch. The original Flex client and VFO code
are under `reference/` outside the Arduino sketch build.

`SIFP1;SIRF1;` enables asynchronous `SIFP` and `SIRF` reports on the CAT connection.
The decoder reads `VS` supply voltage, `PT` PA temperature, and `LT` LPA
temperature into `K4Info`; absent readings stay `NAN` and the Health screen
renders `--`. The Health screen also tracks the lowest supply voltage during
the last transmission. These observed K4 report fields are not fully documented
in the D12 Programmer's Reference. The K4's TX report supplies ALC bars and
compression, not mic dB.
K4/0 and QRP watt scaling still need validation on a physical radio.

## Desktop path

`simulator/k4_client.cpp` uses the same `K4Protocol` decoder over a desktop
TCP socket and publishes JSON snapshots to standard output. The Bun server in
`simulator/server.js` starts or stops it when a user enters a radio IP and
serves the browser preview on localhost. It stores no Wi-Fi password.
`simulator/preview.js` draws with sample controls or the live snapshot. Its
drawing code is separate from the Arduino UI; visual changes need an explicit
update in both. It does not emulate the ESP32, display controller or inputs.
Its Setup page uses the localhost preview address; the firmware Setup page
uses the ESP32's own IP and mDNS hostname.

The desktop server probes each local IPv4 interface through the same client
executable and shared discovery parser. Manual IP entry remains available
when broadcasts do not cross the user's router.

## Browser installer

GitHub Pages serves `docs/index.html` from the fork's `main` branch. ESP Web
Tools reads `docs/firmware/manifest.json` and flashes the ESP32-S3 bootloader,
partition table, boot app selector, and K4 application at their listed offsets.
The published application is built from a clean checkout without `secrets.h`;
the firmware's local setup page collects Wi-Fi credentials after installation.
The physical display and desktop preview share the K4 decoder, while the
installer only delivers firmware and does not handle radio data.
