// SliceOled - a round desk meter for FlexRadio 6000 / 8000 / Aurora radios,
// for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.
//
// Turn the knob to change screens:
//   1. Radio: S-meter, slice, mode and frequency on receive; forward power,
//      SWR and mic level on transmit; standby / powered-off messages otherwise
//   2. Meters: bar graphs for S-meter, RF power, mic level and compression
//   3. Radio health: supply voltage (and its lowest point on transmit), PA
//      current and temperature, fan speed, PA fault status
//   4. Setup: the web address for choosing the radio (shown automatically
//      at start-up if no radio has been chosen yet)
// When the radio starts transmitting while the Setup screen is showing, the
// display jumps to the Radio screen; the other screens stay where they are.
//
// VFO mode (once "Knob tuning" is turned on on the setup page): tap the
// Radio screen and the knob tunes the slice shown, like a FlexControl; tap
// the frequency to go back. See Vfo.cpp.
//
// The radio connection is a non-GUI API client, so it never takes a SmartSDR
// slot. It is read-only unless knob tuning is turned on; then it may only
// tune the slice shown and make a slice active.
//
// Settings: config.h    Wi-Fi and optional radio IP: secrets.h (optional)
// Radio choice: web page at http://sliceoled.local/ (or the display's IP):
// pick a discovered radio or type an IP; saved in flash.
// Wi-Fi: from the web page (saved in flash) or secrets.h. With neither, or if
// it can't connect in the first 45 s, the display starts its own open network
// "SliceOled-XXXX"; join it from a phone to choose the Wi-Fi network.

#include <WiFi.h>
#include "config.h"
#if __has_include("secrets.h")
#include "secrets.h"
#else                             // no secrets.h: Wi-Fi is set from the display's setup network
const char* WIFI_SSID = "";
const char* WIFI_PASS = "";
const char* FLEX_IP = "";
#endif
#include "Flex.h"
#include "Setup.h"
#include "UI.h"
#include "Touch.h"
#include "Knob.h"
#include "Vfo.h"
#include "version.h"

#if TOUCH_TEST
// Rotary encoder pins, for the test build only (Knob.cpp decodes it normally)
#define PIN_ENC_A 8
#define PIN_ENC_B 7
#endif


static int screen = SCREEN_RADIO;
static bool dirty = true;
static uint32_t lastDraw = 0, lastTick = 0, lastWifiTry = 0;
static bool wasConnected = false;
static bool everConnected = false;   // splash until the first Wi-Fi connection
static uint32_t wifiStartMs = 0, apStopAt = 0;
static const uint32_t AP_FALLBACK_MS = 45000;   // never connected this long: start the setup network

#if TOUCH_TEST
// ---- Hardware test build (config.h TOUCH_TEST) ----
// Shows and prints touches, and counts every edge on both knob pins so we can
// see how many edges one click of the knob makes. Never returns.
static volatile long testEdges = 0;
void IRAM_ATTR onTestEdge() { testEdges = testEdges + 1; }

static void runTouchTest() {
  Serial.printf("Touch test: chip %s, ID 0x%02X\n", touchChipId() ? "found" : "NOT found", touchChipId());
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), onTestEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), onTestEdge, CHANGE);
  char last[24] = "";
  int lx = 0, ly = 0;
  bool wasDown = false;
  long lastEdges = 0;
  uint32_t lastDraw = 0, lastKnobMs = 0;
  while (true) {
    TouchEvent ev;
    if (touchPoll(ev)) {
      snprintf(last, sizeof(last), ev.kind == TOUCH_LONG ? "LONG %d,%d" : "TAP %d,%d", ev.x, ev.y);
      lx = ev.x; ly = ev.y;
      Serial.printf("Touch: %s\n", last);
    }
    TouchRaw r = touchRaw();
    if (r.down && !wasDown) Serial.printf("Touch: down raw %d,%d -> screen %d,%d\n", r.rawX, r.rawY, r.x, r.y);
    if (!r.down && wasDown) Serial.println("Touch: up");
    wasDown = r.down;
    // Knob: report the edge count once it has been still for half a second,
    // with the pin levels where it came to rest.
    long e = testEdges;
    if (e != lastEdges) { lastEdges = e; lastKnobMs = millis(); }
    if (lastKnobMs && millis() - lastKnobMs > 500) {
      lastKnobMs = 0;
      Serial.printf("Knob: %ld edges so far, at rest A=%d B=%d\n", e, digitalRead(PIN_ENC_A), digitalRead(PIN_ENC_B));
    }
    if (millis() - lastDraw > 50) {
      lastDraw = millis();
      uiTouchTest(r.down, r.x, r.y, last, lx, ly, e, touchChipId());
    }
    delay(2);
  }
}
#endif

static void startWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);          // power-save drops broadcast packets (radio discovery)
  WiFi.setAutoReconnect(true);
  lastWifiTry = wifiStartMs = millis();
  if (setupHaveWifi()) WiFi.begin(setupWifiSsid(), setupWifiPass());
  else setupStartAp();           // nothing set yet: go straight to the setup network
}

void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);      // never stall the display when no serial monitor is reading
  delay(300);
  Serial.println("\nSliceOled " FW_VERSION " starting");

  if (!uiInit()) {
    Serial.println("Display init failed (PSRAM enabled? Tools > PSRAM > OPI PSRAM)");
    while (true) delay(1000);
  }
  bool touchOk = touchBegin();
  Serial.printf("Touch: %s (ID 0x%02X)\n", touchOk ? "found" : "not found", touchChipId());
#if TOUCH_TEST
  runTouchTest();
#endif
  setupLoadWifi(WIFI_SSID, WIFI_PASS);   // saved on the display, else secrets.h
  uiSplash("Connecting to Wi-Fi", setupWifiSsid());
  setupLoadRadio(FLEX_IP);       // saved choice from the web page, else FLEX_IP
  setupLoadOptions();            // knob tuning switch (off until turned on on the web page)

  knobBegin();
  vfoBegin();

  startWifi();
}

void loop() {
  uint32_t now = millis();

  // ---- Wi-Fi state ----
  bool connected = WiFi.status() == WL_CONNECTED;
  if (connected && !wasConnected) {
    Serial.printf("Wi-Fi connected, IP %s\n", WiFi.localIP().toString().c_str());
    everConnected = true;
    flexBegin();
    setupBegin();
    dirty = true;
  } else if (!connected && wasConnected) {
    Serial.println("Wi-Fi lost");
    flexWifiLost();
    lastWifiTry = now;            // let auto-reconnect work before nudging
    dirty = true;
  }
  if (setupTakeJoinRequest()) {  // new details saved on the setup page
    Serial.printf("Wi-Fi: joining '%s'\n", setupWifiSsid());
    WiFi.mode(setupApActive() ? WIFI_AP_STA : WIFI_STA);
    WiFi.disconnect();
    WiFi.begin(setupWifiSsid(), setupWifiPass());
    lastWifiTry = now;            // give it 30 s before any nudge
  }
  if (!connected && setupHaveWifi() && now - lastWifiTry > 30000) {   // nudge if auto-reconnect stalls
    WiFi.disconnect();
    WiFi.begin(setupWifiSsid(), setupWifiPass());
    lastWifiTry = now;
  }
  wasConnected = connected;

  // ---- Wi-Fi setup network ----
  // Start it if the display has never got onto Wi-Fi since power-up (wrong
  // password, new house...). A dropout after it has worked doesn't start it.
  if (!connected && !everConnected && !setupApActive() && now - wifiStartMs > AP_FALLBACK_MS) {
    Serial.println("Wi-Fi: can't connect, starting the setup network");
    setupStartAp();
  }
  static bool apWasOn = false;
  if (setupApActive() && !apWasOn) { screen = SCREEN_SETUP; dirty = true; lastDraw = 0; }
  apWasOn = setupApActive();
  // Once on the home network, keep the setup network a minute so the phone can
  // read the new address, then close it.
  if (setupApActive() && connected) {
    if (!apStopAt) apStopAt = now + 60000;
    else if ((int32_t)(now - apStopAt) >= 0) { setupStopAp(); apStopAt = 0; dirty = true; }
  } else apStopAt = 0;

  setupLoop();

  // ---- Radio ----
  FlexState before = flex.state;
  if (flexLoop() && screen != SCREEN_SETUP) dirty = true;
  if (flex.state != before) {
    Serial.printf("Flex: state %d -> %d\n", before, flex.state);
    dirty = true;
  }

  // ---- Touch: taps enter / leave VFO mode and press its buttons ----
  TouchEvent tev;
  if (touchPoll(tev) && vfoTouch(tev, screen == SCREEN_RADIO)) { dirty = true; lastDraw = 0; }
  if (vfoLoop()) dirty = true;
  if (vfoActive() && screen != SCREEN_RADIO) vfoExit("screen changed");   // never tune unseen

  // ---- Knob: tunes in VFO mode, otherwise changes screens ----
  int32_t steps = knobTake();
  if (vfoKnob(steps)) {
    if (steps) { dirty = true; lastDraw = 0; }
  } else if (steps != 0) {
    screen = (screen + (steps > 0 ? 1 : SCREEN_COUNT - 1)) % SCREEN_COUNT;
    dirty = true;
    lastDraw = 0;                 // respond immediately
  }

  // ---- Jump from the Setup screen to the Radio screen when transmit starts ----
  static bool wasTx = false;
  bool isTx = flex.state == FLEX_TX;
  if (isTx && !wasTx && screen == SCREEN_SETUP) {
    screen = SCREEN_RADIO;
    dirty = true;
    lastDraw = 0;
  }
  wasTx = isTx;

  // ---- First start with no radio chosen: show where to go ----
  static bool setupShown = false;
  if (!setupShown && connected && flex.state == FLEX_NO_RADIO && now > 15000) {
    setupShown = true;
    screen = SCREEN_SETUP;
    dirty = true;
  }

  // ---- Once a second: refresh anyway ----
  if (now - lastTick >= 1000) {
    lastTick = now;
    dirty = true;
  }

  // ---- Redraw: ~15 fps while radio meters are live, otherwise ~6 fps ----
  bool live = (screen == SCREEN_RADIO || screen == SCREEN_METERS) && (flex.state == FLEX_RX || flex.state == FLEX_TX);
  uint32_t minGap = live ? 66 : 150;
  if (live) dirty = true;         // keep the meter falling smoothly between packets
  if (dirty && (now - lastDraw >= minGap || lastDraw == 0)) {
    if (!everConnected && !setupApActive()) {
      uiSplash("Connecting to Wi-Fi", setupWifiSsid());
    } else {
      UiStatus st{connected, connected ? WiFi.localIP().toString() : String(), flexRadioIp(),
                  setupApActive() ? setupApName() : "", setupWifiSsid()};
      uiDraw(screen, st);
    }
    dirty = false;
    lastDraw = now;
  }

  delay(2);
}
