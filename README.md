# SliceOled for Elecraft K4

SliceOled is a round desk meter for the **Elecraft K4** and the
**Waveshare ESP32-S3-Knob-Touch-LCD-1.8**. This fork is under development.
The first K4 version is read-only: the knob changes screens, and touch does
not tune the radio.

The screen shows frequency, mode and S-meter on receive; forward power, SWR,
ALC and compression on transmit. ALC is the K4's reported meter value, not a
microphone level in dB. The Health screen shows K4 supply voltage, PA
temperature and LPA temperature. Unavailable readings show `--`.

The original display has a 360×360 IPS LCD. Its `Canvas16` buffer in PSRAM
is sent to the panel after each frame to avoid flicker. The existing Waveshare
display driver, rotary encoder and touch wiring are retained.

## Try it on a PC or Mac

The browser preview is a screen simulator, not an ESP32 or QSPI emulator.
It can display sample values without a radio, or **live K4 CAT readings** over
your local network. The C++ K4 protocol decoder is shared with the firmware.

You need [Bun](https://bun.sh/) and a C++17 compiler. From the repository root:

```powershell
# Windows (MinGW g++)
g++ -std=c++17 simulator/k4_client.cpp SliceOled/K4Protocol.cpp -lws2_32 -o simulator/k4_client.exe
bun simulator/server.js
```

```sh
# macOS (Apple clang)
clang++ -std=c++17 simulator/k4_client.cpp SliceOled/K4Protocol.cpp -o simulator/k4_client
bun simulator/server.js
```

Open **http://127.0.0.1:8764/**, choose **Live K4**, then select
**Find K4 on this network** or enter the K4's IPv4 address. Select
**Connect to K4**. The K4 and computer must be able to
reach each other on TCP port 9200. Use the screen buttons, arrow keys, or
mouse wheel to change pages. No Wi-Fi password is stored by the desktop app.
Live receive status was verified against a K4 CAT connection; transmit meter
behavior still needs an on-air or dummy-load check.

The desktop preview's Setup screen shows the **local preview address** and
labels the **K4 IP** separately. On physical hardware, Setup shows the
ESP32 display's IP and `sliceoled.local`; those are the addresses for its web
setup page. The K4 IP is only for the CAT connection.

To look at sample screens without installing anything, open
`simulator/index.html` directly in a desktop browser and leave **Sample data**
selected. Live mode requires the local server above.

## Build for the Waveshare display

Install **esp32 by Espressif Systems** in Arduino IDE Boards Manager (build
checked with 3.3.6) and **GFX Library for Arduino** by moononournation in
Library Manager (build checked with 1.7.0). The existing
display code uses the ESP32-S3 QSPI panel; no external wiring is required.

Open `SliceOled/SliceOled.ino` and choose these **Tools** settings:

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| USB CDC On Boot | Enabled |
| Flash Size | 16MB (128Mb) |
| PSRAM | OPI PSRAM |
| Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |

Select the board's port and upload. The board has two processors sharing USB-C.
If upload reports an ESP32 instead of an ESP32-S3, turn the USB-C plug over,
select the new port, and retry.

On first boot, the display starts a `SliceOled-XXXX` setup network if Wi-Fi
has not been saved. Join it from a phone and enter your 2.4 GHz Wi-Fi details
on its setup page. Once connected, open **http://sliceoled.local/** or the IP
shown on the Setup screen. The page lists K4 radios found by UDP discovery
(`findk4` on port 9100); you can select one or enter its IPv4 address. The
choice is saved in flash. Discovery broadcasts usually do not cross routers;
use the IP field when the K4 is on another subnet.

For optional built-in defaults, copy `SliceOled/secrets.example.h` to
`SliceOled/secrets.h` and set `WIFI_SSID`, `WIFI_PASS`, and optionally `K4_IP`.
`secrets.h` is ignored by git. **Only put Wi-Fi passwords in `secrets.h` or
the device's setup page.** The setup page saves credentials in ESP32 flash.

## Current K4 behavior

The K4 CAT connection is on TCP port 9200. The client requests frequency,
mode, transmit status and high-resolution S-meter readings, enables K4 TX
meter reports, enables asynchronous supply and temperature reports with `RDY;`,
and sends `PING;` once per second to keep the session alive.
The CAT commands that enable reports affect this client session; no tune,
transmit, power, or antenna commands are sent.

The firmware shows S-meter dBm with a one-second peak hold, frequency in MHz,
forward watts, SWR, ALC bars and compression. In split operation it displays
the selected TX VFO frequency while transmitting. The K4 has no FlexRadio
slice or SmartSDR station concept; the display labels the active VFO `A` or
`B`. The Health screen reads supply voltage, PA temperature, and LPA temperature
from `SIFP` and `SIRF` reports. K4/0 and QRP power scaling,
and the assumed 42-bar ALC full scale, need validation with TX responses.

The main receiver reports `SMH` dBm and `SM` bars. The `$` variants report
the sub receiver and are not used for this display. When the main receiver
reports `SMH+000` with zero bars, the decoder shows **S0 / 0 bars** instead
of misreporting S9+73 or inventing a dBm measurement. If `SMH` is
unusable while bars are nonzero, it leaves
the numeric S reading unavailable until a valid high-resolution reply arrives.

The previous Flex implementation is preserved under `reference/` for context.
It is outside the Arduino sketch folder and is not built. See
[ARCHITECTURE.md](ARCHITECTURE.md) for the module boundaries and data flow.

## Verification

Native parser test on Windows:

```powershell
g++ -std=c++17 -Wall -Wextra -Werror simulator/test_k4_protocol.cpp SliceOled/K4Protocol.cpp -o simulator/test_k4_protocol.exe
simulator/test_k4_protocol.exe
```

The test covers frequency, mode, S-meter, TX meters, TX state and captured
discovery reply formats from TR4W. It does not prove K4 behavior on a physical
radio.

## References and licenses

- [Elecraft K4 Programmer's Reference](https://ftp.elecraft.com/K4/Manuals%20Downloads/K4ProgrammersReferencerev.D12.html)
- [TR4W-D12 K4 discovery and CAT implementation](https://github.com/TR4W/TR4W-D12)
- [Third-party notices](THIRD_PARTY_NOTICES.md)
