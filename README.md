# SliceOled for Elecraft K4

SliceOled is a round desk meter for the **Elecraft K4** and the
**Waveshare ESP32-S3-Knob-Touch-LCD-1.8**. This fork is under development.
The first K4 version is read-only: the knob changes screens, and touch does
not tune the radio.

**Thanks to Mike Walker VA3MW for the original project which connected to Flex.** I just adapted it to talk to the K4 via the network.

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

## Set up the Waveshare display

Use the **Waveshare ESP32-S3-Knob-Touch-LCD-1.8** and a USB-C data cable. The
current K4 firmware is **1.5.2-k4**. Open the
[browser installer](https://ny4i.github.io/SliceLiteK4/) in Chrome or Edge on
a computer, connect the display, and select its ESP32-S3 serial port. The
installer image has no built-in Wi-Fi credentials. On a first install, choose
to erase old settings; on an update, keep settings to retain saved Wi-Fi and
the K4 IP. After flashing, continue with the Wi-Fi and K4 setup in steps 5–6
below. If the installer cannot see the ESP32-S3, try the USB-C orientation
described in step 4.

To build and upload from source instead:

1. Download or clone [SliceLiteK4](https://github.com/ny4i/SliceLiteK4). Install
   **esp32 by Espressif Systems** in Arduino IDE Boards Manager (build checked
   with 3.3.6) and **GFX Library for Arduino** by moononournation in Library
   Manager (build checked with 1.7.0). No external wiring is required.
2. Choose how to provide Wi-Fi details:

   - **Build them in:** copy `SliceOled/secrets.example.h` to
     `SliceOled/secrets.h`. Replace `WIFI_SSID` and `WIFI_PASS` with the name
     and password of a 2.4 GHz network. Optionally set `K4_IP` to the radio's
     IPv4 address, or leave it empty and choose the radio later.
   - **Set them from a phone:** leave `secrets.h` absent. After upload, the
     display starts its own Wi-Fi setup network.
3. Open `SliceOled/SliceOled.ino` in Arduino IDE and choose these **Tools**
   settings:

   | Setting | Value |
   |---|---|
   | Board | ESP32S3 Dev Module |
   | USB CDC On Boot | Enabled |
   | Flash Size | 16MB (128Mb) |
   | PSRAM | OPI PSRAM |
   | Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |

4. Select the board's serial port and upload. This board can expose a different
   processor depending on USB-C plug orientation. If the upload tool identifies
   a plain ESP32 instead of an **ESP32-S3**, unplug the cable at the display,
   turn that USB-C plug over, reconnect, select the newly appearing port, and
   upload again. The BOOT switch is normally not needed.
5. If you did not build in Wi-Fi details, turn the knob to the Setup screen.
   Join the open `SliceOled-XXXX` network shown there from a phone. Stay on it
   even if the phone says it has no internet. Open **http://192.168.4.1/** in
   the phone's browser if the setup page does not appear automatically. Choose
   your 2.4 GHz network, enter its password, and select **Save and connect**.
   The display shows its new IP address after joining your network. Reconnect
   the phone to your normal Wi-Fi before opening that address.
6. On a phone or computer that can reach the display, open
   **http://sliceoled.local/** or the display IP shown on its Setup screen.
   Choose a K4 found on the page, or enter its IPv4 address under **Type an IP
   address**. The display connects to the K4's CAT port 9200. If the K4 is on
   another subnet or VLAN, discovery may not find it; enter its IP directly
   and make sure TCP port 9200 is reachable. The selected IP is saved in the
   display's flash. Turn the knob to see the Radio, Meters, and Health screens.

### Wi-Fi changes and recovery

Wi-Fi credentials saved through the setup page take priority over values in
`secrets.h`. To use changed built-in credentials, open the setup page and select
**Forget Wi-Fi**; the display restarts and uses `secrets.h` if present. Without
built-in credentials, it starts `SliceOled-XXXX` again. If the saved network
cannot be joined after a fresh power-up, the setup network appears after about
45 seconds. Join it, open **http://192.168.4.1/**, and enter the correct
credentials. If `sliceoled.local` does not resolve on your network, use the IP
shown on the display.

`secrets.h` is ignored by git. **Only put Wi-Fi passwords in `secrets.h` or the
device's setup page.** The setup page saves credentials in ESP32 flash.

## Current K4 behavior

The K4 CAT connection is on TCP port 9200. The client requests frequency,
mode, transmit status and high-resolution S-meter readings, enables K4 TX
meter reports, enables asynchronous supply and temperature reports with
`SIFP1;SIRF1;`, and sends `PING;` once per second to keep the session alive.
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
