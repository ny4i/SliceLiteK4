# Porting SliceOled to another display: AI prompt

Use this with an AI coding assistant that can read and edit the files in this repository and
run a compiler, such as [Claude Code](https://claude.com/claude-code). Open the repository folder
in it, fill in the **[brackets]**, and paste the whole prompt.

If you have the display maker's example code, put it in a `vendor-demo/` folder in the repository
first: it's the most reliable source of pin numbers and start-up settings.

---

## The prompt

```text
I want to run this SliceOled FlexRadio meter project on different hardware.

## My hardware
- Board / microcontroller: [e.g. ESP32-S3 DevKitC-1 N16R8, LilyGO T-Display S3, Heltec WiFi Kit 32 V3]
- Display: [size and type, e.g. 1.3" 128x64 monochrome OLED / 1.28" 240x240 round colour IPS]
- Display controller chip: [e.g. SH1106, SSD1306, SSD1309, SSD1327, SSD1351, ST7789, GC9A01, ILI9341]
- Connection and pins: [e.g. I2C: SDA=21, SCL=22, address 0x3C, no reset pin]
                       [or SPI: MOSI=11, SCLK=12, CS=10, DC=9, RST=8, backlight=7]
- Inputs: [e.g. KY-040 rotary encoder: A=32, B=33, push=25 / two buttons on 0 and 14 / touch / none]
- Power-only extras: [e.g. backlight pin, display power-enable pin, or "none"]
- Maker's example code: [in vendor-demo/ / link / "none"]

## What the project is
SliceOled is an Arduino sketch for an ESP32. It connects to a FlexRadio over Wi-Fi as a
read-only, non-GUI API client and shows an S-meter on receive and power/SWR/mic on transmit.
The sketch is in the SliceOled/ folder. Read README.md and all the source files before changing
anything.

## What to keep
- Keep Flex.cpp, Flex.h, Setup.cpp and Setup.h unchanged. They are the FlexRadio API client
  (discovery, TCP 4992 status, VITA-49 meters on UDP) and the web setup page. They don't depend
  on the screen. The client is read-only unless the owner turns on "Knob tuning" on the setup
  page (and ENABLE_RADIO_CONTROL in config.h is true, the default); even then it may only send
  "slice tune" and "slice set <n> active=1", through sendControl(), which
  checks every command against that list. Don't add any other command that changes the radio.
- Knob.cpp reads a rotary encoder (the Waveshare knob pulses one pin per click; normal quadrature encoders work too); change only its pins if you have one.
  Touch.cpp is for this board's CST816 touch chip (I2C 11/12, INT 9, RST 10): replace it for a
  different touch chip, or leave it out if there is no touchscreen.
- VFO mode (Vfo.cpp) needs a way to enter and leave it and to press its buttons. On this board
  that is a tap. Without a touchscreen, use a push button instead: short press enters and
  leaves, long press steps through the buttons. With no encoder, leave VFO mode out and keep
  ENABLE_RADIO_CONTROL false.
- Keep the web setup page, the saved radio choice, and the automatic jump from the Setup screen
  to the Radio screen when transmit starts.
- Keep Wi-Fi details in secrets.h only (git ignores it). Never put my password in another file.

## What to change
1. Display driver: remove Display_ST77916.*, esp_lcd_st77916.*, Canvas16.h and
   LICENSE-MeteoPlaneRadar.txt, and use a well-known library for my controller:
   - monochrome OLED (SSD1306/SH1106/SSD1309): U8g2 in full-buffer mode (..._F_...) or Adafruit_SSD1306/SH110X
   - colour OLED or TFT: Arduino_GFX ("GFX Library for Arduino") or TFT_eSPI
   Draw each frame into an off-screen buffer (U8g2 full buffer, Arduino_Canvas, or a TFT_eSPI
   sprite) and send it to the screen once per frame, so the meters don't flicker. Check the
   buffer fits in RAM; use PSRAM for large colour screens if the board has it.
   For I2C OLEDs, set the bus to 400 kHz (or higher if the controller allows) so 10+ frames a
   second are possible.
2. Screen layouts in UI.cpp: redesign the four screens (Radio, Meters, Radio health, Setup) for
   my display's size, shape and colours.
   Keep uiInit(), uiSplash() and uiDraw() with the same signatures so SliceOled.ino keeps working.
   Information, most important first:
   - Receive: S-meter (arc on round screens, bar on rectangular) scaled S0..S9 over the first
     60 % and S9..S9+60 over the rest, with marks at S1, 3, 5, 7, 9, +20, +40, +60 if they fit;
     the existing meter ballistics (instant attack, fall-back, 1 s peak hold); the S reading
     (e.g. "S7" or "S9+12"); the slice letter and mode; the frequency as 14.074.000.
   - Transmit: forward power bar or arc with the full-scale from flex.powerFullScaleW and the
     peak watts as a number; SWR bar (1.0 to 3.0) and number; mic level bar (-40 to +5 dB).
   - States from flex.state: Standby, Radio off, Starting, No radio, No Wi-Fi, Looking.
   - Meters screen: bars with peak markers for S-meter (receive), RF power and compression
     (transmit, compression = max(0, flex.compDb) on a 0-25 dB scale) and mic level (always).
   - Radio health screen: flex.supplyV and its lowest value during the last transmission,
     flex.paTempC, flex.fanRpm, and flex.paAmps / flex.fetTempC / flex.paStatus when they are
     not NAN / -1 (some radios don't report them). On a small screen this can be a list.
   - Setup screen: the display's IP address, "sliceoled.local", the chosen radio's nickname,
     model and IP, and the firmware version.
   On a small screen, drop the least important items rather than using text too small to read.
   On a monochrome screen, use filled vs outlined segments or inverse video instead of colour,
   and show "S9+" and high SWR in inverse or bold so they still stand out.
3. Inputs: adapt Knob.cpp / Touch.cpp to my inputs. Encoder or buttons switch
   between screens. If radio control is wanted, keep VFO mode working with my inputs (see
   "What to keep"); on a small screen show the VFO buttons as a row or a menu. With no inputs, show the Setup screen until a radio is chosen, then stay on
   the Radio screen.
4. Brightness and screen care: for an OLED, add a config.h setting that dims the screen after
   N minutes with the radio in standby or off, and wakes it on the next state change.
   Shift the layout by one pixel every few minutes to reduce burn-in.
5. Update config.h, README.md (board choice and Tools menu settings in the Arduino IDE,
   libraries to install, wiring table) and THIRD_PARTY_NOTICES.md to match the new hardware.

## Check your work
- Compile with arduino-cli for my board (tell me the exact FQBN and options you used) and fix
  every error and warning you introduced.
- Tell me what to look for when I upload it, and the most likely fixes if the picture is blank,
  upside down, mirrored, shifted or has inverted colours.
```

---

## After the first upload

Describe what you see, or send a photo. Typical one-line fixes:

| What you see | Usually means |
|---|---|
| Nothing at all | Wrong pins, wrong I²C address (try 0x3D), or the backlight / power-enable pin is not switched on |
| Garbage or snow | Wrong controller chosen (SH1106 and SSD1306 look alike but aren't the same) |
| Picture shifted by 2 columns | SH1106 driven as SSD1306, or a column offset needed |
| Upside down / mirrored | Rotation or flip setting |
| Colours wrong (blue looks orange) | RGB / BGR order or colour inversion setting |
| Slow or jerky meters | I²C bus too slow, or the whole screen is redrawn pixel by pixel instead of from a buffer |
