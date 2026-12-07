# SliceOled

A small round desk meter for your **FlexRadio**. It shows the S-meter of the slice you're on
when you receive, and forward power, SWR and mic level when you transmit. Turn the knob for
bar graphs (S-meter, RF power, mic and compression) and a radio health page (supply voltage,
PA temperature, fan), all on a 360×360 round screen. If you turn it on, the knob can also
tune the radio, like a FlexControl.

**Web page:** https://va3mw.github.io/SliceOled/

It runs on the **Waveshare ESP32-S3-Knob-Touch-LCD-1.8**, a ready-made board that needs no
soldering or wiring. Plug it into USB power, put it beside the radio, and it follows whatever
the radio is doing.

<p align="center">
  <img src="docs/screen-rx.png" width="360" alt="SliceOled receiving: S-meter at S9+12 on slice A, USB, 14.225 MHz">
  &nbsp;
  <img src="docs/screen-tx.png" width="360" alt="SliceOled transmitting: 86 W, SWR 1.32, mic -6 dB on slice A, USB, 14.225 MHz">
  <br>
  <em>Receive (left) and transmit (right)</em>
</p>

> The name says "OLED", but this board actually has a round IPS LCD. The project works the same
> on either kind of screen. If you have a different display, see
> [Use a different display](#use-a-different-display-ai-prompt).

---

## What you see

Turn the knob to step through four screens.

**1. Radio**

| Radio is... | The screen shows |
|---|---|
| Receiving | A curved S-meter round the edge (S1 to S9+60), the S reading and dBm, the slice letter and mode, the frequency and the SmartSDR station name |
| Transmitting | Forward power on the curved meter (0–120 W, or 0–600 W for a 500 W Aurora), the SWR and mic level bars, the TX slice and frequency |
| On, but no SmartSDR connected | **Standby** |
| Starting up | **Starting** (the radio answers but isn't ready yet) |
| Switched off or unplugged | **Radio off** |

**2. Meters**

Four bar graphs, each with a peak marker: the **S-meter** on receive, **RF power** and
**compression** (how hard the speech processor is working) on transmit, and **mic level**
all the time, so you can set the mic gain before you key up.

**3. Radio health**

The radio's **supply voltage**, and on transmit its **lowest point** (the "TX low" line), so a
weak power supply or thin cable shows up as a sag. Also the **PA temperature**, **fan speed**
and, on radios that report them, **PA current**, **PA FET temperature** and **PA fault status**.
Values turn amber or red when they're out of the normal range.

<p align="center">
  <img src="docs/screen-meters.png" width="360" alt="SliceOled Meters screen on transmit: RF power 92 W, mic -5 dB, compression 10 dB">
  &nbsp;
  <img src="docs/screen-health.png" width="360" alt="SliceOled Radio health screen: supply 13.95 V, TX low 13.41 V, PA 34 C, fan 1050 rpm">
  <br>
  <em>Meters (left) and Radio health (right)</em>
</p>

If you're on the Setup screen when you key up, the display jumps to the Radio screen by itself.
The other screens stay where they are.

**4. Setup**

The display's web address, the radio it's watching, and the firmware version.

### Tune from the knob (optional VFO mode)

The knob can also tune the radio, much like a FlexControl. It's **off** until you turn it on:
open the display's setup page (see [Choosing the radio](#choosing-the-radio)) and tick
**Let the knob tune the radio** under **Knob tuning (VFO mode)**. This works the same whether
you installed from the browser or built it yourself.

Then **tap the Radio screen** to enter VFO mode. A cyan ring, a **VFO** badge and a
bigger frequency show that the knob now tunes the slice shown. Tap the frequency, or the
**EXIT** button, to go back to changing screens. VFO mode also ends by itself after 20 seconds
without a turn or tap, or if the radio goes to standby.

<p align="center">
  <img src="docs/screen-vfo.png" width="360" alt="SliceOled VFO mode: cyan ring, slice A USB 14.225.300, VFO badge, buttons 100 Hz, SLICE and EXIT">
</p>

- **Turning** tunes by the step size. Turn fast and it moves 5 or 25 times further.
- **STEP** (the button showing the step) cycles 10 Hz, 100 Hz, 1 kHz, 5 kHz and 10 kHz. The
  choice is remembered.
- **SLICE** moves to the next open slice and makes it active.
- **EXIT** leaves VFO mode.

Tuning from SmartSDR, Maestro or a CAT program still works. Once the knob is still, the
display takes the radio's frequency as its new starting point. While you transmit, the knob
does nothing. A slice locked in SmartSDR shows **LOCKED** and isn't tuned.

### It can't change anything on your radio, unless you let it

Out of the box, SliceOled connects as a **read-only, non-GUI client**. It only listens to
status and meter messages and never sends a command that changes the radio.

Once you turn on **Knob tuning** on the setup page, it can send **only two kinds of command**: tune the
slice shown (`slice tune`) and make a slice active (`slice set <n> active=1`). It never keys
the transmitter or changes power, antennas, profiles or any other setting. Every command is
checked against that list before it's sent. Untick the switch and it's read-only again.

Want a firmware that can never tune, whatever the setup page says? Build it yourself with
`ENABLE_RADIO_CONTROL` set to `false` in `config.h`.

Either way, it's a non-GUI client, so it doesn't use one of the radio's SmartSDR client slots.
SmartSDR, Maestro, SmartSDR for iOS and other apps keep working exactly as before.

---

## Contents

- [What you need](#what-you-need)
- [Quick install from your browser](#quick-install-from-your-browser)
- [Setting up Wi-Fi](#setting-up-wi-fi)
- [Build it yourself (Arduino IDE)](#build-it-yourself-arduino-ide)
- [Choosing the radio](#choosing-the-radio)
- [Desk stand (3D print)](#desk-stand-3d-print)
- [Settings](#settings)
- [Troubleshooting](#troubleshooting)
- [How it works](#how-it-works)
- [Use a different display (AI prompt)](#use-a-different-display-ai-prompt)
- [Credits and license](#credits)

---

## What you need

- A **FlexRadio** on your network: a FLEX-6000 or FLEX-8000 series radio, or an Aurora.
- A **Waveshare ESP32-S3-Knob-Touch-LCD-1.8**. Check the exact name, because similar Waveshare
  boards use different wiring.
- A **USB-C data cable**. Some cheap cables only charge; if the computer doesn't see the
  board, try another cable.
- **2.4 GHz Wi-Fi**. The ESP32 has no 5 GHz radio.
- A Windows, Mac or Linux computer, just for the first upload.
- Optional: a 3D printer for the [desk stand](#desk-stand-3d-print).

There are two ways to get SliceOled onto the board:

- **[Quick install from your browser](#quick-install-from-your-browser)**: about five minutes,
  nothing to install. You set the Wi-Fi from your phone afterwards.
- **[Build it yourself](#build-it-yourself-arduino-ide)** with the Arduino IDE, if you want to
  change the code. Allow about an hour the first time, most of it waiting for software to install
  and compile.

You don't need any programming experience for either.

---

## Quick install from your browser

1. On a Windows, Mac or Linux computer, open **Chrome** or **Edge** (other browsers can't talk to
   USB devices) and go to **https://va3mw.github.io/SliceOled/#install**.
2. Plug the board into the computer with a USB-C data cable.
3. Click **Install SliceOled**, choose the board's port from the list, then click **Install**.
   If you're asked whether to erase the device, choose yes for a first install.
4. Wait about a minute until it says the installation is complete.

> **The board has two chips** that share one USB-C port, and which one you reach depends on
> which way up the plug is inserted. If the installer says it can't identify the chip, or that
> it's an ESP32 rather than an ESP32-S3, **flip the USB-C plug over** and try again.

The display starts up in Wi-Fi setup mode. Carry on with [Setting up Wi-Fi](#setting-up-wi-fi).

Prefer the command line? Download `SliceOled-x.y.z.bin` from the
[latest release](https://github.com/va3mw/SliceOled/releases/latest) and write it at address 0:
`esptool.py --chip esp32s3 write_flash 0x0 SliceOled-x.y.z.bin`

**To update later**, run the installer again and **don't** erase the device: your Wi-Fi and radio
choice are kept.

---

## Setting up Wi-Fi

If the display has no Wi-Fi details, or can't join its network within 45 seconds of starting, it
makes its own Wi-Fi network for setup and shows **Wi-Fi setup** on the screen.

<p align="center">
  <img src="docs/screen-wifi.png" width="320" alt="SliceOled Wi-Fi setup screen: join SliceOled-3F2A, then open 192.168.4.1">
</p>

1. On your phone (or a laptop), join the Wi-Fi network shown on the display. It's called
   **SliceOled-** followed by four letters and numbers, and has no password.
2. The setup page usually opens by itself. If it doesn't, open a browser and go to
   **http://192.168.4.1**.
3. Under **Wi-Fi**, the networks the display can hear are listed with their signal strength. Tap
   yours (2.4 GHz only; tap **Find networks** to look again), type its password and tap
   **Save and connect** once. Tick **Show password** to check what you typed: phone keyboards
   like to capitalise the first letter or add a space.
4. Keep the page open. It counts the seconds while the display joins, then shows the display's
   new address, for example `http://192.168.1.142/`. Your phone may drop off the display's
   network for a moment while it switches over; the page carries on when it's back.
5. About a minute after joining, the display closes its setup network. Put your phone back on
   your normal Wi-Fi and open **http://sliceoled.local/** (or the address on the display) to
   choose the radio. See [Choosing the radio](#choosing-the-radio).

If it can't join, the page says why within about ten seconds:

| The page says | What to do |
|---|---|
| **Wrong password?** | Tick **Show password**, correct it and save again. |
| **Network not found** | The network is 5 GHz only, or out of range. Choose a 2.4 GHz network, or move the display closer. |
| **Still trying to join** | Check the password and network, then save again. |

If it never manages to join, the display keeps its setup network open, so you can always get back
to the page and try again.

To change networks later, use the same **Wi-Fi** section on the setup page (on your normal network,
at http://sliceoled.local/). **Forget Wi-Fi** removes the saved details and restarts the display.
Updating the firmware keeps the saved Wi-Fi and radio choice.

---

## Build it yourself (Arduino IDE)

### Step 1: Install the Arduino IDE

Download and install **Arduino IDE 2** from https://www.arduino.cc/en/software.
(On Windows you can also run `winget install ArduinoSA.IDE.stable`.)

### Step 2: Add ESP32 support

1. Open the Arduino IDE.
2. Go to **Tools → Board → Boards Manager**.
3. Search for **esp32** and install **esp32 by Espressif Systems** (tested with 3.3.x).

### Step 3: Install the display library

Go to **Tools → Manage Libraries**, search for **GFX Library for Arduino** by
*moononournation* and install it (tested with 1.7.0).

That's the only library you need.

### Step 4: Download SliceOled

On this GitHub page, click the green **Code** button, then **Download ZIP**, and unzip it
anywhere. (Or, with git: `git clone https://github.com/va3mw/SliceOled`.)

### Step 5: Enter your Wi-Fi details (optional)

You can skip this step and set the Wi-Fi from your phone after uploading (see
[Setting up Wi-Fi](#setting-up-wi-fi)). To build the details in instead:

1. Open the `SliceOled` folder inside the download.
2. Make a copy of `secrets.example.h` and name the copy **`secrets.h`**.
3. Open `secrets.h` in any text editor (Notepad is fine) and type in your Wi-Fi name and password:

   ```cpp
   const char* WIFI_SSID = "your-network-name";
   const char* WIFI_PASS = "your-password";
   const char* FLEX_IP   = "";
   ```

   Leave `FLEX_IP` empty for now. You can choose the radio from a web page later
   (see [Choosing the radio](#choosing-the-radio)).

### Step 6: Open the sketch and choose the board settings

1. In the Arduino IDE, choose **File → Open** and open `SliceOled/SliceOled.ino`.
2. Plug the board into your computer.
3. Set these options in the **Tools** menu:

   | Setting | Value |
   |---|---|
   | Board | **ESP32S3 Dev Module** |
   | Port | the COM port that appeared when you plugged in the board |
   | USB CDC On Boot | **Enabled** |
   | Flash Size | **16MB (128Mb)** |
   | PSRAM | **OPI PSRAM** |
   | Partition Scheme | **16M Flash (3MB APP/9.9MB FATFS)** |

### Step 7: Upload

Click the **Upload** button (the right-arrow icon).

> **Be patient the first time.** The first build compiles the whole ESP32 system and the
> display library, which can take **15–20 minutes** on Windows. Later builds take about a minute.

> **Important: the board has two chips.** It has the ESP32-S3 that runs the display and a
> second, plain ESP32, which share one USB-C port. **Which chip you reach depends on which way up
> the USB-C plug is inserted.** If the upload fails with `This chip is ESP32, not ESP32-S3`,
> unplug the cable, **flip the plug over**, plug it back in, choose the new port under
> **Tools → Port**, and upload again.

When the output ends with `Hash of data verified`, the upload worked. The screen shows
**Connecting to Wi-Fi**, then the Radio screen. If you skipped Step 5, it shows **Wi-Fi setup**
instead: see [Setting up Wi-Fi](#setting-up-wi-fi).

### Step 8: Done

- If you have **one FlexRadio** on the same network, the display finds it by itself within a few
  seconds.
- If you have **more than one**, or the radio is on a **different subnet or VLAN**, the display
  switches to the Setup screen and shows a web address. Go to [Choosing the radio](#choosing-the-radio).

You can now unplug the board from the computer and power it from any USB charger.

---

## Choosing the radio

Open a web browser on any computer or phone on the same network and go to:

- **http://sliceoled.local/**, or
- the IP address shown on the display's **Setup** screen (turn the knob to reach it).

<p align="center">
  <img src="docs/screen-setup.png" width="360" alt="SliceOled Setup screen showing the display's IP address 192.168.1.142, sliceoled.local, and the chosen radio">
  <br>
  <em>The Setup screen: the address to type into your browser, and the radio being watched</em>
</p>

The page lists every FlexRadio it can hear on the network, with its model, nickname, callsign and
who is connected. Click **Use this radio**, or type an IP address and click **Use this IP**.
The choice is saved on the display and survives restarts and power cuts.

The same page has the **Knob tuning (VFO mode)** switch, which lets the knob
[tune the radio](#tune-from-the-knob-optional-vfo-mode). It's off until you tick it.

> Radios announce themselves with network broadcasts, and broadcasts usually stop at a router.
> A radio on another subnet, VLAN or over a VPN won't appear in the list, but it works fine if
> you **type its IP address**.

**Forget saved** clears the saved choice and goes back to the `FLEX_IP` in `secrets.h` (or
automatic discovery if that's empty).

---

## Desk stand (3D print)

<p align="center">
  <img src="docs/stand.png" width="560" alt="SliceOled desk stand: a round cradle tilted back 45 degrees, and the underside with four pockets for stick-on feet">
</p>

**[Download the stand (STL)](hardware/SliceOled-stand.stl)**

- Holds the display tilted back 45°, so you can read it from your chair.
- Grips only the black base (the bottom 6 mm), so the knob ring turns freely. Hold the
  display in with double-sided tape on the floor of the cradle.
- The top of the cradle is open, leaving room for a flat right-angle USB-C plug and the
  board's switch.
- Four pockets underneath take 10 mm stick-on rubber feet, so it doesn't slide when you
  turn the knob.
- About 71 × 54 × 50 mm.

---

## Settings

Open `SliceOled/config.h` to change these, then upload again:

| Setting | What it does |
|---|---|
| `BACKLIGHT_PERCENT` | Screen brightness, from 0 to 100. |
| `KNOB_REVERSED` | Set to `true` if turning the knob clockwise goes the wrong way. |
| `FLEX_POWER_FULL_SCALE_W` | Full scale of the power meter in watts. `0` picks it from the radio's serial number: if the third group is `051x` or `052x` (a 500 W Aurora) the scale is 600 W; every other radio gets 120 W. Either way, full power sits a little below the top of the scale. Set it yourself if, for example, you run a 6700 at low power and want more resolution. |
| `FLEX_METER_PORT` | The UDP port the radio sends meter data to (default 4993). Change it only if another program on the network already uses it. |
| `ENABLE_RADIO_CONTROL` | `true` (default): [knob tuning](#tune-from-the-knob-optional-vfo-mode) can be turned on with the switch on the setup page (it starts off). `false`: a strictly read-only build; the switch is greyed out. |
| `VFO_IDLE_TIMEOUT_S` | Seconds without a knob turn or tap before VFO mode ends by itself (default 20). |
| `VFO_ACCEL_5X_MS`, `VFO_ACCEL_25X_MS` | Tuning speed-up: while the knob spins with clicks closer together than these many milliseconds on average, each click moves 5× or 25× the step (defaults 40 and 20). Make them smaller if the speed-up kicks in too easily. |
| `TOUCH_TEST` | Leave `false`. `true` builds a hardware test that shows touches on screen and prints them, and knob counts, to the Serial Monitor. |

---

## Troubleshooting

| Problem | Fix |
|---|---|
| `This chip is ESP32, not ESP32-S3` | Flip the USB-C plug over and choose the new port (see Step 7). |
| No COM port appears | Try a different USB-C cable (it must carry data, not just charge). |
| Upload keeps failing | Hold **BOOT**, tap **RST**, release BOOT, then upload again. |
| Screen stays black | Check that **PSRAM** is **OPI PSRAM** and **USB CDC On Boot** is **Enabled**, then upload again. |
| Stuck on "Connecting to Wi-Fi" | Check the Wi-Fi name and password (they're case-sensitive), and make sure the network is 2.4 GHz. After 45 seconds the display starts its own setup network so you can fix them: see [Setting up Wi-Fi](#setting-up-wi-fi). |
| Screen shows **Wi-Fi setup** | It has no Wi-Fi details, or couldn't join its network. Follow [Setting up Wi-Fi](#setting-up-wi-fi). |
| Setup page says **Wrong password?** | Tick **Show password**, fix the password and save again. Passwords are case-sensitive. |
| No networks listed on the setup page | Tap **Find networks** and wait a few seconds. Only 2.4 GHz networks show up. |
| Phone joined SliceOled-XXXX but no page opened | Open a browser and go to **http://192.168.4.1**. Some phones need mobile data turned off while you do this. |
| **Radio off** but the radio is on | The display can't reach that IP. Check the IP on the setup page, and that the display and radio can reach each other (same network, or routed between subnets). |
| **Standby** while SmartSDR is running | SmartSDR is connected to a different radio than the one the display is watching. Check the setup page. |
| Radio list on the web page is empty | The radio is on a different subnet or VLAN, or your Wi-Fi blocks broadcasts (some **mesh** systems and "AP / client isolation" settings do). Type the radio's IP instead. |
| `sliceoled.local` doesn't open | Some networks and older Android phones don't support `.local` names. Use the IP address shown on the Setup screen. |
| Meters frozen, frequency still updates | A firewall between the display and the radio blocks UDP port 4993. Allow it, or pick another `FLEX_METER_PORT`. |
| Knob goes the wrong way | Set `KNOB_REVERSED` to `true` in `config.h`. |
| Tapping the screen does nothing | Turn on **Knob tuning** on the setup page. VFO mode also needs the Radio screen showing and the radio receiving with a slice open. |
| VFO shows an error such as **Out of range** | The radio refused the command. The Serial Monitor shows the command and the radio's error code. |

To see what the display is doing, keep it plugged into the computer and open
**Tools → Serial Monitor** at **115200 baud**. It logs Wi-Fi, connection and TX/RX changes.

**Found a problem, or have a concern or suggestion?** Please
[open an issue](https://github.com/va3mw/SliceOled/issues/new) on GitHub. Say which radio and
SliceOled version you have (the version is on the Setup screen), and paste the Serial Monitor
output if you can.

---

## How it works

SliceOled uses the same open network API as SmartSDR and every other FlexRadio app:

| What | Port | Used for |
|---|---|---|
| Discovery broadcasts | UDP 4992 | Lists the radios on the network for the setup page |
| API connection | TCP 4992 | Model, nickname, slices (frequency, mode, active/TX, lock), connected stations, transmit state; in VFO mode also `slice tune` and `slice set <n> active=1` |
| Meter stream (VITA-49) | UDP 4993 | Slice signal level, forward power, SWR, mic level and compression (10–40 times a second), plus supply voltage, PA temperature and fan speed when they change |
| Ping | ICMP | Telling "switched off" apart from "on but not ready" |

The slice shown is the **active** slice on receive and the **TX** slice on transmit. The meters
have instant attack, a smooth fall-back and a one-second peak hold, so SSB voice peaks are
readable.

### Files

| File | What it does | Depends on the screen? |
|---|---|---|
| `Flex.cpp` / `Flex.h` | FlexRadio API client: discovery, connection, slice and meter parsing | **No**, works on any ESP32 |
| `Setup.cpp` / `Setup.h` | The web setup page, the saved radio and Wi-Fi choices, and the `SliceOled-XXXX` Wi-Fi setup network | **No** |
| `SliceOled.ino` | Wi-Fi and the main loop | No |
| `Knob.cpp` / `Knob.h` | Knob: one pin pulses per click, A or B by direction; also works with normal quadrature encoders | A little (pins 8 and 7) |
| `Touch.cpp` / `Touch.h` | CST816 touch: taps and long presses | **Yes** (I2C pins 11/12, INT 9, RST 10) |
| `Vfo.cpp` / `Vfo.h` | VFO mode: tuning, speed-up and the on-screen buttons table | Button positions only |
| `UI.cpp` / `UI.h` | Screen layouts (S-meter arc, power, SWR and mic bars, the Meters and Health screens) | **Partly**: standard Arduino_GFX calls, laid out for a 360×360 round screen |
| `Display_ST77916.*`, `Canvas16.h`, `esp_lcd_st77916.*` | Driver for this board's screen | **Yes**, replace for other screens |
| `FreeSans*.h` | Fonts | No |
| `config.h`, `secrets.h` | Your settings (`secrets.h` is optional) | No |
| `tools/render_screens.py` | Draws the README screenshots on a PC with the same layout and fonts (`pip install pillow`) | Not part of the firmware |

---

## Use a different display (AI prompt)

Have a different screen? A round GC9A01, a rectangular ST7789, an SSD1306 or SH1106
OLED, a LilyGO T-Display, an M5Stack, a CYD ("Cheap Yellow Display")... The FlexRadio part
(`Flex.cpp`, `Setup.cpp`) works on any ESP32, so only the display driver and the screen layouts
need to change. An AI coding assistant such as [Claude Code](https://claude.com/claude-code) can
do that for you. This project was built with it.

### Before you start, find out

1. **The exact board or display model**, from the box, the listing or the label.
2. **The display controller chip**, for example SSD1306, SH1106, SSD1327, ST7789, GC9A01, ILI9341.
3. **The size, shape and colours**, for example 128×64 monochrome, 240×240 round colour, 320×170.
4. **How it's connected**: I²C or SPI, and **which pins**.
5. **The inputs** you have: a knob (rotary encoder), buttons, a touchscreen, or none.
6. **The maker's example code**, if any. It has the right pin numbers.

### How to do it with Claude Code

1. Install Claude Code (https://claude.com/claude-code). It runs in a terminal, in VS Code or in
   the Claude desktop app.
2. Clone this repository and open the folder in Claude Code:
   ```
   git clone https://github.com/va3mw/SliceOled
   cd SliceOled
   ```
3. If you have the maker's example code, copy it into a subfolder such as `vendor-demo/`.
4. Copy the prompt below, fill in the parts in **[brackets]**, and paste it in.
5. Upload, look, and say what's wrong. "Upside down", "colours inverted", "shifted 20 pixels
   left", "text too small" (a photo helps). These are usually one-line fixes.

### The prompt

Copy everything in the box. A longer version with extra notes for small monochrome OLEDs is in
[docs/AI_PORTING_PROMPT.md](docs/AI_PORTING_PROMPT.md).

```text
I want to run this SliceOled FlexRadio meter project on different hardware.

My hardware:
- Board / microcontroller: [e.g. ESP32-S3 DevKitC, LilyGO T-Display S3, Heltec WiFi Kit 32]
- Display: [e.g. 1.3" SH1106 128x64 monochrome OLED] using the [controller chip] controller
- Connection and pins: [e.g. I2C, SDA=21, SCL=22, address 0x3C]  (or "see vendor-demo/")
- Inputs: [e.g. rotary encoder on pins 32/33 with push button on 25 / two buttons / touchscreen / none]
- Maker's example code: [vendor-demo/ folder, or "none"]

Please:
1. Read the README and the code first. Keep Flex.cpp, Flex.h, Setup.cpp and Setup.h unchanged:
   they are the FlexRadio API client (read-only unless knob tuning is turned on) and the web
   setup page, and do not depend on the screen. Adapt Knob.cpp and Touch.cpp to my inputs.
2. Replace the screen driver (Display_ST77916.*, esp_lcd_st77916.*, Canvas16.h) with one that
   works for my display. Prefer a well-known library (Arduino_GFX, Adafruit_GFX + the matching
   driver, U8g2 for monochrome OLEDs, or TFT_eSPI) and draw into an off-screen buffer that is sent
   to the screen in one go, so meters don't flicker.
3. Redesign the four screens in UI.cpp to fit my display's size, shape and colours. Keep the same
   information, in this order of importance:
   - Receive: S-meter bar or arc with S1..S9 and S9+ marks and a 1 s peak hold, the S reading,
     slice letter and mode, frequency in MHz (e.g. 14.074.000).
   - Transmit: forward power bar with the watts number, SWR bar and number, mic level bar.
   - Status messages: Standby, Radio off, Starting, No radio, No Wi-Fi.
   - Meters screen: bars with peak markers for S-meter, RF power, mic level and compression.
   - Radio health screen: supply voltage and its lowest point on transmit, PA temperature,
     fan speed (plus PA current, FET temperature and fault status where the radio reports them).
   - Setup screen: the display's IP address, sliceoled.local, the chosen radio, the version.
   If the screen is too small for everything, drop the less important items rather than
   making text unreadable.
4. Update the input handling in SliceOled.ino for my inputs (or, if there are none, show the
   Setup screen only until a radio is chosen, then stay on the Radio screen).
5. Update config.h, README.md (board settings in the Arduino IDE Tools menu, libraries to
   install, wiring) and THIRD_PARTY_NOTICES.md to match.
6. Compile with arduino-cli for my board to make sure it builds, and fix any errors.
Do not put my Wi-Fi password in any file except secrets.h, which git ignores.
```

### Tips

- **Name the exact model.** Similar-sounding boards often have completely different pins.
- **Start small.** If the screen won't show anything, ask for a "hello world" test sketch for the
  display first, then come back to the full port.
- **Monochrome OLEDs** (SSD1306/SH1106, 128×64) are small: expect a simplified layout, such as a
  horizontal S-meter bar, the S reading and the frequency.
- **Watch for burn-in.** OLED pixels that stay lit for months fade. Ask for "dim the screen after
  10 minutes of no radio activity" or "move the layout by a pixel every few minutes".
- **Keep secrets out of git.** If you publish your version, check `secrets.h` isn't included.

---

## Credits

- Display driver layer (ST77916 QSPI set-up, screen updates, backlight) from
  [Chuck3CZ/WS-Knob-MeteoPlaneRadar](https://github.com/Chuck3CZ/WS-Knob-MeteoPlaneRadar), MIT.
- `esp_lcd_st77916` component by Espressif, Apache-2.0.
- Fonts: GNU FreeFont, via the Adafruit GFX Library font conversions.
- FlexRadio SmartSDR API: [FlexRadio SmartSDR API wiki](https://github.com/flexradio/smartsdr-api-docs/wiki).
- Built with [Claude Code](https://claude.com/claude-code).

FlexRadio, SmartSDR, Maestro and Aurora are trademarks of FlexRadio Systems.

## License

MIT, see [LICENSE](LICENSE). Third-party files keep their own licenses, listed in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
