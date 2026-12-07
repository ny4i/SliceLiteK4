#include "UI.h"
#include "Vfo.h"
#include "config.h"
#include "Flex.h"
#include "version.h"
#include <Arduino_GFX_Library.h>
#include "Display_ST77916.h"
#include "Canvas16.h"
#include "FreeSans9pt7b.h"
#include "FreeSans12pt7b.h"
#include "FreeSansBold12pt7b.h"
#include "FreeSansBold18pt7b.h"
#include "FreeSansBold24pt7b.h"
#include <math.h>
#include <time.h>

// ---- colours (RGB565) ----
static constexpr uint16_t c565(uint32_t rgb) {
  return (uint16_t)(((rgb >> 8) & 0xF800) | ((rgb >> 5) & 0x07E0) | ((rgb >> 3) & 0x001F));
}
static const uint16_t BLACK      = 0x0000;
static const uint16_t TEXT       = c565(0xF1EFE8);
static const uint16_t MUTED      = c565(0x888780);
static const uint16_t DIM        = c565(0x444441);
static const uint16_t TICK_MID   = c565(0x5F5E5A);
static const uint16_t LABEL      = c565(0xB4B2A9);
static const uint16_t WARN       = c565(0xF09595);

static const int CX = LCD_WIDTH / 2, CY = LCD_HEIGHT / 2;
static Canvas16* gfx = nullptr;

// ---- text helpers ----
static int textWidth(const char* s, const GFXfont* f, int size = 1) {
  int16_t x1, y1; uint16_t w, h;
  gfx->setFont(f);
  gfx->setTextSize(size);
  gfx->getTextBounds(s, 0, 100, &x1, &y1, &w, &h);
  return w + x1;   // include left bearing so centring is visual
}

static void text(const char* s, int x, int baseline, const GFXfont* f, uint16_t col, int size = 1) {
  gfx->setFont(f);
  gfx->setTextSize(size);
  gfx->setTextColor(col);
  gfx->setCursor(x, baseline);
  gfx->print(s);
}

static void textC(const char* s, int cx, int baseline, const GFXfont* f, uint16_t col, int size = 1) {
  text(s, cx - textWidth(s, f, size) / 2, baseline, f, col, size);
}

static void ring(int x, int y, int r, int thick, uint16_t col) {
  for (int i = 0; i < thick; i++) gfx->drawCircle(x, y, r - i, col);
}

static void hline(int y, int halfW, uint16_t col) {
  gfx->drawFastHLine(CX - halfW, y, halfW * 2, col);
}

static void polar(float deg, float r, int& x, int& y) {
  float a = deg * (float)M_PI / 180.0f;
  x = CX + (int)lroundf(r * sinf(a));
  y = CY - (int)lroundf(r * cosf(a));
}

static void dots(int active) {
  for (int i = 0; i < SCREEN_COUNT; i++) {
    int x = CX + i * 16 - (SCREEN_COUNT - 1) * 8, y = LCD_HEIGHT - 24;
    if (i == active) gfx->fillCircle(x, y, 4, TEXT);
    else gfx->drawCircle(x, y, 4, MUTED);
  }
}

// ---- screen 1: FlexRadio meters ----
// A 270-degree segmented arc runs round the edge (gap at the bottom for the
// RX/TX badge). RX: S-meter. TX: forward power on the arc, SWR and mic bars
// in the middle.

static const uint16_t SEG_OFF  = c565(0x262624);
static const uint16_t RX_COL   = c565(0x5DCAA5);   // teal
static const uint16_t OVER_COL = c565(0xF0997B);   // coral, above S9
static const uint16_t TX_COL   = c565(0xF09595);   // red-ish badge
static const uint16_t PWR_COL  = c565(0xFAC775);   // amber
static const uint16_t OK_COL   = c565(0x97C459);   // green
static const float ARC_START = -135.0f, ARC_SWEEP = 270.0f;
static const int ARC_R0 = 148, ARC_R1 = 172, SEGS = 45;

static void polarF(float deg, float r, int& x, int& y) { polar(deg, r, x, y); }

// Filled ring sector between compass angles a0..a1 (degrees, 0 = up, clockwise)
static void sector(float a0, float a1, int r0, int r1, uint16_t col) {
  int steps = max(1, (int)ceilf((a1 - a0) / 2.0f));
  for (int i = 0; i < steps; i++) {
    float aa = a0 + (a1 - a0) * i / steps, ab = a0 + (a1 - a0) * (i + 1) / steps;
    int ox1, oy1, ox2, oy2, ix1, iy1, ix2, iy2;
    polarF(aa, r1, ox1, oy1); polarF(ab, r1, ox2, oy2);
    polarF(aa, r0, ix1, iy1); polarF(ab, r0, ix2, iy2);
    gfx->fillTriangle(ox1, oy1, ox2, oy2, ix1, iy1, col);
    gfx->fillTriangle(ix1, iy1, ox2, oy2, ix2, iy2, col);
  }
}

static float fracToDeg(float f) { return ARC_START + ARC_SWEEP * f; }

// Segmented arc gauge. colFn gives the lit colour for a position 0..1.
static void arcGauge(float value, float peak, uint16_t (*colFn)(float)) {
  const float step = ARC_SWEEP / SEGS, gap = 1.6f;
  for (int i = 0; i < SEGS; i++) {
    float mid = (i + 0.5f) / SEGS;
    bool lit = !isnan(value) && mid <= value;
    float a0 = ARC_START + i * step + gap / 2, a1 = ARC_START + (i + 1) * step - gap / 2;
    sector(a0, a1, ARC_R0, ARC_R1, lit ? colFn(mid) : SEG_OFF);
  }
  if (!isnan(peak) && peak > 0.01f) {
    float a = fracToDeg(min(peak, 1.0f));
    sector(a - 0.9f, a + 0.9f, ARC_R0 - 3, ARC_R1 + 3, TEXT);
  }
}

static void arcLabel(float frac, const char* s, uint16_t col) {
  int x, y;
  polarF(fracToDeg(frac), 131, x, y);
  textC(s, x, y + 6, &FreeSans9pt7b, col);
}

// Horizontal segmented bar, x from cx-halfW to cx+halfW
static void hBar(int cx, int y, int halfW, int h, float value, float peak, uint16_t (*colFn)(float)) {
  const int n = 24;
  float segW = (2.0f * halfW) / n;
  for (int i = 0; i < n; i++) {
    float mid = (i + 0.5f) / n;
    bool lit = !isnan(value) && mid <= value;
    int x0 = cx - halfW + (int)(i * segW) + 1;
    gfx->fillRect(x0, y, max(1, (int)segW - 2), h, lit ? colFn(mid) : SEG_OFF);
  }
  if (!isnan(peak) && peak > 0.01f) {
    int x = cx - halfW + (int)(min(peak, 1.0f) * 2 * halfW);
    gfx->fillRect(x - 1, y - 3, 3, h + 6, TEXT);
  }
}

// S-meter scale: S0..S9 (6 dB per unit) fills 60 %, S9..S9+60 the rest.
static float sFrac(float dbm) {
  if (isnan(dbm)) return NAN;
  float f = dbm <= -73.0f ? (dbm + 127.0f) / 54.0f * 0.6f : 0.6f + (dbm + 73.0f) / 60.0f * 0.4f;
  return constrain(f, 0.0f, 1.0f);
}
static uint16_t sCol(float f) { return f <= 0.6f ? RX_COL : OVER_COL; }
static uint16_t pwrCol(float f) { return f <= 0.9f ? PWR_COL : WARN; }
static float swrFrac(float s) { return isnan(s) ? NAN : constrain((s - 1.0f) / 2.0f, 0.0f, 1.0f); }   // 1.0 .. 3.0
static uint16_t swrCol(float f) { return f < 0.25f ? OK_COL : (f < 0.5f ? PWR_COL : WARN); }        // <1.5, <2, above
static float micFrac(float db) { return isnan(db) ? NAN : constrain((db + 40.0f) / 45.0f, 0.0f, 1.0f); } // -40 .. +5 dBFS
static uint16_t micCol(float f) { return f < 30.0f / 45 ? RX_COL : (f <= 40.0f / 45 ? OK_COL : WARN); } // -10..0 green

// Meter ballistics: instant attack, steady fall, short peak hold.
struct Needle {
  float disp = NAN, peak = NAN;
  uint32_t peakMs = 0, lastMs = 0;
  uint32_t holdMs = 1500;   // how long the peak marker holds
  bool snap = false;        // after the hold: true = drop straight to the level, false = fall slowly
  void update(float target, float fallPerS) {
    uint32_t now = millis();
    float dt = lastMs ? (now - lastMs) / 1000.0f : 0;
    lastMs = now;
    if (isnan(target)) { disp = peak = NAN; return; }
    if (isnan(disp) || target >= disp) disp = target;
    else disp = max(target, disp - fallPerS * dt);
    if (isnan(peak) || disp >= peak) { peak = disp; peakMs = now; }
    else if (now - peakMs > holdMs) {
      if (snap) { peak = disp; peakMs = now; }
      else peak = max(disp, peak - fallPerS * 0.5f * dt);
    }
  }
};
static Needle pNeedle;
static Needle newMicNeedle() { Needle n; n.holdMs = 1000; n.snap = true; return n; }   // mic: 1 s peak hold
static Needle micNeedle = newMicNeedle();
static Needle newSNeedle() { Needle n; n.holdMs = 1000; n.snap = true; return n; }       // S-meter: 1 s peak hold
static Needle sNeedle = newSNeedle();

static void badge(int cx, int y, const char* s, uint16_t bg) {
  int w = textWidth(s, &FreeSansBold12pt7b) + 22;
  gfx->fillRoundRect(cx - w / 2, y - 14, w, 28, 14, bg);
  textC(s, cx, y + 8, &FreeSansBold12pt7b, BLACK);
}

static void sliceHeader(int y, uint16_t col) {
  if (!flex.haveSlice) return;
  char letter[2] = {flex.sliceLetter, 0};
  int mw = flex.mode[0] ? textWidth(flex.mode, &FreeSansBold12pt7b) : 0;
  int total = 26 + (mw ? 8 + mw : 0);
  int x0 = CX - total / 2;
  gfx->fillRoundRect(x0, y - 19, 26, 26, 6, col);
  textC(letter, x0 + 13, y, &FreeSansBold12pt7b, BLACK);
  if (mw) text(flex.mode, x0 + 34, y, &FreeSansBold12pt7b, col);
}

static void fmtFreq(char* buf, size_t n, double mhz) {
  long long hz = llround(mhz * 1e6);
  snprintf(buf, n, "%lld.%03lld.%03lld", hz / 1000000, (hz / 1000) % 1000, hz % 1000);
}

static void radioMessage(const char* big, uint16_t bigCol, const char* l1, const char* l2,
                         const char* pill, uint16_t pillCol, const char* l3 = nullptr) {
  arcGauge(NAN, NAN, sCol);
  textC(big, CX, 150, &FreeSansBold18pt7b, bigCol);
  if (l1) textC(l1, CX, 184, &FreeSans9pt7b, MUTED);
  if (l2) textC(l2, CX, 207, &FreeSans9pt7b, MUTED);
  if (l3) textC(l3, CX, 240, &FreeSans9pt7b, RX_COL);
  badge(CX, 296, pill, pillCol);
}

static void drawRadio(const UiStatus& st) {
  char buf[48], buf2[48], setupUrl[40];
  const char* name = flex.nickname[0] ? flex.nickname : "FlexRadio";
  snprintf(setupUrl, sizeof(setupUrl), "setup: %s", st.ip.c_str());
  switch (flex.state) {
    case FLEX_NO_WIFI:
      radioMessage("No Wi-Fi", WARN, "display is offline", nullptr, "--", MUTED);
      break;
    case FLEX_CHECKING:
      radioMessage("Looking", TEXT, "for the radio at", st.radioIp, "...", MUTED, setupUrl);
      break;
    case FLEX_OFF:
      snprintf(buf, sizeof(buf), "%s does not answer", st.radioIp);
      radioMessage("Radio off", WARN, "powered off or unplugged", buf, "OFF", MUTED, setupUrl);
      break;
    case FLEX_NO_API:
      radioMessage("Starting", PWR_COL, "radio answers ping but", "is not ready yet", "WAIT", PWR_COL);
      break;
    case FLEX_NO_RADIO:
      radioMessage("No radio", TEXT, "choose one on the web page", "sliceoled.local", "SET", MUTED, setupUrl);
      break;
    case FLEX_STANDBY:
      snprintf(buf, sizeof(buf), "%s %s", name, flex.model);
      radioMessage("Standby", PWR_COL, "no operator connected", buf, "STBY", PWR_COL);
      break;
    case FLEX_RX: {
      if (!flex.haveSlice) {
        radioMessage("No slice", TEXT, "operator connected,", "no slice open", "RX", RX_COL);
        break;
      }
      sNeedle.update(flex.sDbm, 40.0f);             // falls back at 40 dB per second
      arcGauge(sFrac(sNeedle.disp), sFrac(sNeedle.peak), sCol);
      const char* lab[] = {"1", "3", "5", "7", "9", "+20", "+40", "+60"};
      const float dbm[] = {-121, -109, -97, -85, -73, -53, -33, -13};
      for (int i = 0; i < 8; i++) arcLabel(sFrac(dbm[i]), lab[i], i < 5 ? LABEL : OVER_COL);

      sliceHeader(110, RX_COL);
      float d = sNeedle.peak;                       // S reading holds the highest peak for 1 s
      if (isnan(d)) snprintf(buf, sizeof(buf), "S --");
      else if (d <= -73.0f) snprintf(buf, sizeof(buf), "S%d", (int)constrain(floorf((d + 127.0f) / 6.0f), 0, 9));
      else snprintf(buf, sizeof(buf), "S9+%d", (int)lroundf(d + 73.0f));
      textC(buf, CX, 170, &FreeSansBold24pt7b, d > -73.0f ? OVER_COL : TEXT);
      if (!isnan(d)) { snprintf(buf, sizeof(buf), "%.0f dBm", d); textC(buf, CX, 196, &FreeSans12pt7b, MUTED); }
      fmtFreq(buf, sizeof(buf), flex.freqMHz);
      textC(buf, CX, 238, &FreeSansBold18pt7b, TEXT);
      const char* sub = flex.station[0] ? flex.station : name;
      if (textWidth(sub, &FreeSans9pt7b) < 140) textC(sub, CX, 262, &FreeSans9pt7b, MUTED);
      badge(CX, 296, "RX", RX_COL);
      break;
    }
    case FLEX_TX: {
      float fs = flex.powerFullScaleW;
      pNeedle.update(flex.fwdW, fs * 0.6f);
      micNeedle.update(flex.micPeakDb, 30.0f);
      float pf = isnan(pNeedle.disp) ? NAN : constrain(pNeedle.disp / fs, 0.0f, 1.0f);
      float pp = isnan(pNeedle.peak) ? NAN : constrain(pNeedle.peak / fs, 0.0f, 1.0f);
      arcGauge(pf, pp, pwrCol);
      for (int i = 0; i <= 4; i++) {
        snprintf(buf, sizeof(buf), "%.0f", fs * i / 4);
        arcLabel(i / 4.0f, buf, i == 4 ? WARN : LABEL);
      }

      sliceHeader(106, TX_COL);
      // power: show the held peak so SSB voice is readable
      float w = pNeedle.peak;
      if (isnan(w)) snprintf(buf, sizeof(buf), "-- W");
      else snprintf(buf, sizeof(buf), w < 10 ? "%.1f W" : "%.0f W", w);
      textC(buf, CX, 158, &FreeSansBold24pt7b, PWR_COL);

      // SWR row
      text("SWR", CX - 85, 186, &FreeSans9pt7b, MUTED);
      float sf = swrFrac(flex.swr);
      bool swrValid = !isnan(flex.swr) && !isnan(w) && w > 1.0f;
      snprintf(buf, sizeof(buf), swrValid ? "%.2f" : "--", flex.swr);
      text(buf, CX + 85 - textWidth(buf, &FreeSansBold12pt7b), 188, &FreeSansBold12pt7b, swrValid ? swrCol(sf) : MUTED);
      hBar(CX, 196, 85, 9, swrValid ? sf : NAN, NAN, swrCol);

      // Mic row
      text("MIC", CX - 85, 228, &FreeSans9pt7b, MUTED);
      float m = micNeedle.peak;                     // number shows the held peak
      if (isnan(m)) snprintf(buf2, sizeof(buf2), "--");
      else snprintf(buf2, sizeof(buf2), "%.0f dB", m);
      text(buf2, CX + 85 - textWidth(buf2, &FreeSansBold12pt7b), 230, &FreeSansBold12pt7b,
           isnan(m) ? MUTED : micCol(micFrac(m)));
      hBar(CX, 238, 85, 9, micFrac(flex.micDb), micFrac(micNeedle.peak), micCol);

      fmtFreq(buf, sizeof(buf), flex.freqMHz);
      if (flex.haveSlice) textC(buf, CX, 270, &FreeSans12pt7b, TEXT);
      badge(CX, 300, "TX", TX_COL);
      break;
    }
  }
  if (flex.state != FLEX_RX) sNeedle = newSNeedle();
  if (flex.state != FLEX_TX) { pNeedle = Needle(); micNeedle = newMicNeedle(); }
  dots(SCREEN_RADIO);
}

// ---- VFO mode (knob tunes the radio) ----
// Deliberately different from the normal Radio screen so nobody tunes by
// accident: cyan ring, VFO badge, a bigger frequency and the buttons.
static const uint16_t VFO_COL = c565(0x4FC3F7);   // cyan
static const uint16_t BTN_BG  = c565(0x1C2B33);

static void drawVfo() {
  char buf[40];
  ring(CX, CY, 177, 4, VFO_COL);
  // small S-meter bar so you still see signals while tuning
  sNeedle.update(flex.sDbm, 40.0f);
  hBar(CX, 62, 70, 7, sFrac(sNeedle.disp), sFrac(sNeedle.peak), sCol);
  sliceHeader(100, VFO_COL);
  bool locked = flexSliceLocked();
  long long hz = vfoShownHz();
  snprintf(buf, sizeof(buf), "%lld.%03lld.%03lld", hz / 1000000, (hz / 1000) % 1000, hz % 1000);
  textC(buf, CX, 170, &FreeSansBold24pt7b, locked ? MUTED : TEXT);
  const char* err = flexControlError();
  if (locked) textC("LOCKED in SmartSDR", CX, 200, &FreeSans9pt7b, WARN);
  else if (err[0]) textC(err, CX, 200, &FreeSans9pt7b, WARN);
  else textC("tap here to exit", CX, 200, &FreeSans9pt7b, DIM);
  badge(CX, 232, "VFO", VFO_COL);
  for (int i = 0; i < vfoButtonCount(); i++) {
    const VfoButton& b = vfoButton(i);
    int x, y, w, h;
    vfoButtonRect(i, x, y, w, h);
    bool on = b.enabled();
    gfx->fillRoundRect(x, y, w, h, h / 2, BTN_BG);
    gfx->drawRoundRect(x, y, w, h, h / 2, on ? VFO_COL : DIM);
    textC(b.label(), x + w / 2, y + h / 2 + 6, &FreeSans9pt7b, on ? TEXT : DIM);
  }
}

// ---- shared: what to show when there is nothing live ----
static const char* stateWord(uint16_t& col) {
  col = TEXT;
  switch (flex.state) {
    case FLEX_NO_WIFI:  col = WARN;    return "No Wi-Fi";
    case FLEX_CHECKING:                return "Looking";
    case FLEX_OFF:      col = WARN;    return "Radio off";
    case FLEX_NO_API:   col = PWR_COL; return "Starting";
    case FLEX_NO_RADIO:                return "No radio";
    case FLEX_STANDBY:  col = PWR_COL; return "Standby";
    case FLEX_RX:       col = RX_COL;  return "Receiving";
    case FLEX_TX:       col = TX_COL;  return "Transmitting";
  }
  return "";
}

static void notLive(const char* title, const char* l1, const char* l2, int screen) {
  ring(CX, CY, 173, 1, DIM);
  textC(title, CX, 66, &FreeSans9pt7b, MUTED);
  uint16_t col;
  const char* w = stateWord(col);
  textC(w, CX, 168, &FreeSansBold18pt7b, col);
  if (l1) textC(l1, CX, 204, &FreeSans9pt7b, MUTED);
  if (l2) textC(l2, CX, 226, &FreeSans9pt7b, MUTED);
  dots(screen);
}

// One labelled row: label left, value right, optional bar underneath.
static const int ROW_HALF = 112;
static void rowText(int y, const char* label, const char* value, uint16_t valCol) {
  text(label, CX - ROW_HALF, y, &FreeSans9pt7b, MUTED);
  text(value, CX + ROW_HALF - textWidth(value, &FreeSansBold12pt7b), y, &FreeSansBold12pt7b, valCol);
}

// ---- screen 2: bar graphs - S-meter, RF power, mic, compression ----
static Needle mS = newSNeedle(), mPwr, mMic = newMicNeedle(), mComp = newMicNeedle();

static float compFrac(float db) { return isnan(db) ? NAN : constrain(db / 25.0f, 0.0f, 1.0f); }   // 0 .. 25 dB
static uint16_t compCol(float f) { return f <= 15.0f / 25 ? OK_COL : (f <= 20.0f / 25 ? PWR_COL : WARN); }

static void drawMeters() {
  bool rx = flex.state == FLEX_RX, tx = flex.state == FLEX_TX;
  if (!rx && !tx) {
    notLive("meters", flex.state == FLEX_STANDBY ? "meters show when SmartSDR" : nullptr,
            flex.state == FLEX_STANDBY ? "is connected to the radio" : nullptr, SCREEN_METERS);
    mS = newSNeedle(); mPwr = Needle(); mMic = newMicNeedle(); mComp = newMicNeedle();
    return;
  }
  ring(CX, CY, 173, 1, DIM);
  textC("meters", CX, 58, &FreeSans9pt7b, MUTED);
  char buf[24];
  const int BAR_H = 12, Y0 = 98, DY = 52;

  // S-meter (receive only; blank while transmitting, as SmartSDR does)
  mS.update(rx && flex.haveSlice ? flex.sDbm : NAN, 40.0f);
  float d = mS.peak;
  if (isnan(d)) snprintf(buf, sizeof(buf), "--");
  else if (d <= -73.0f) snprintf(buf, sizeof(buf), "S%d", (int)constrain(floorf((d + 127.0f) / 6.0f), 0, 9));
  else snprintf(buf, sizeof(buf), "S9+%d", (int)lroundf(d + 73.0f));
  rowText(Y0, "S-METER", buf, isnan(d) ? MUTED : (d > -73.0f ? OVER_COL : TEXT));
  hBar(CX, Y0 + 8, ROW_HALF, BAR_H, sFrac(mS.disp), sFrac(mS.peak), sCol);

  // RF power (transmit only)
  float fs = flex.powerFullScaleW;
  mPwr.update(tx ? flex.fwdW : NAN, fs * 0.6f);
  float w = mPwr.peak;
  if (isnan(w)) snprintf(buf, sizeof(buf), "--");
  else snprintf(buf, sizeof(buf), w < 10 ? "%.1f W" : "%.0f W", w);
  rowText(Y0 + DY, "RF POWER", buf, isnan(w) ? MUTED : PWR_COL);
  hBar(CX, Y0 + DY + 8, ROW_HALF, BAR_H, isnan(mPwr.disp) ? NAN : constrain(mPwr.disp / fs, 0.0f, 1.0f),
       isnan(w) ? NAN : constrain(w / fs, 0.0f, 1.0f), pwrCol);

  // Mic level (live on receive too, so the level can be set before keying)
  mMic.update(flex.micPeakDb, 30.0f);
  float m = mMic.peak;
  if (isnan(m) || m < -100) snprintf(buf, sizeof(buf), "--");
  else snprintf(buf, sizeof(buf), "%.0f dB", m);
  rowText(Y0 + 2 * DY, "MIC", buf, (isnan(m) || m < -100) ? MUTED : micCol(micFrac(m)));
  hBar(CX, Y0 + 2 * DY + 8, ROW_HALF, BAR_H, micFrac(flex.micDb), micFrac(mMic.peak), micCol);

  // Compression: level into the speech clipper above 0 dBFS (transmit only)
  float c = tx && !isnan(flex.compDb) ? max(0.0f, flex.compDb) : NAN;
  mComp.update(c, 20.0f);
  float cp = mComp.peak;
  if (isnan(cp)) snprintf(buf, sizeof(buf), "--");
  else snprintf(buf, sizeof(buf), "%.0f dB", cp);
  rowText(Y0 + 3 * DY, "COMP", buf, isnan(cp) ? MUTED : compCol(compFrac(cp)));
  hBar(CX, Y0 + 3 * DY + 8, ROW_HALF, BAR_H, compFrac(mComp.disp), compFrac(cp), compCol);

  badge(CX, 306, tx ? "TX" : "RX", tx ? TX_COL : RX_COL);
  dots(SCREEN_METERS);
}

// ---- screen 3: radio health - supply, PA, fan ----
static float txLowV = NAN;        // lowest supply voltage during the last transmission
static bool healthWasTx = false;

static uint16_t voltCol(float v) { return (v < 12.5f || v > 14.8f) ? WARN : (v < 13.0f ? PWR_COL : OK_COL); }
static uint16_t tempCol(float c) { return c > 70 ? WARN : (c > 55 ? PWR_COL : TEXT); }

static void trackHealth() {       // called every frame from uiDraw, whatever the screen
  bool tx = flex.state == FLEX_TX;
  if (tx && !healthWasTx) txLowV = NAN;
  if (tx && !isnan(flex.supplyV)) txLowV = isnan(txLowV) ? flex.supplyV : min(txLowV, flex.supplyV);
  healthWasTx = tx;
  if (flex.state != FLEX_TX && flex.state != FLEX_RX && flex.state != FLEX_STANDBY) txLowV = NAN;
}

static void drawHealth() {
  if (flex.state != FLEX_RX && flex.state != FLEX_TX && flex.state != FLEX_STANDBY) {
    notLive("radio health", "readings show once the", "display is connected", SCREEN_HEALTH);
    return;
  }
  ring(CX, CY, 173, 1, DIM);
  textC("radio health", CX, 58, &FreeSans9pt7b, MUTED);
  char name[48];
  snprintf(name, sizeof(name), "%s", flex.nickname[0] ? flex.nickname : "FlexRadio");
  if (flex.model[0]) { strlcat(name, "  ", sizeof(name)); strlcat(name, flex.model, sizeof(name)); }
  if (textWidth(name, &FreeSansBold12pt7b) > 250) snprintf(name, sizeof(name), "%s", flex.model);
  textC(name, CX, 92, &FreeSansBold12pt7b, TEXT);

  struct Row { const char* label; char value[16]; uint16_t col; };
  Row rows[6]; int n = 0;
  auto add = [&](const char* label, uint16_t col, const char* fmt, float v) {
    if (n >= 6) return;
    rows[n].label = label; rows[n].col = col;
    if (isnan(v)) { strlcpy(rows[n].value, "--", sizeof(rows[n].value)); rows[n].col = MUTED; }
    else snprintf(rows[n].value, sizeof(rows[n].value), fmt, v);
    n++;
  };
  add("Supply", isnan(flex.supplyV) ? MUTED : voltCol(flex.supplyV), "%.2f V", flex.supplyV);
  if (!isnan(txLowV)) add("TX low", voltCol(txLowV), "%.2f V", txLowV);
  if (!isnan(flex.paAmps)) add("PA current", TEXT, "%.1f A", flex.paAmps);
  add("PA temp", isnan(flex.paTempC) ? MUTED : tempCol(flex.paTempC), "%.0f C", flex.paTempC);
  if (!isnan(flex.fetTempC)) add("PA FETs", tempCol(flex.fetTempC), "%.0f C", flex.fetTempC);
  add("Fan", TEXT, "%.0f rpm", flex.fanRpm);

  // Spread the rows between y = 130 and 270
  int dy = n > 1 ? min(34, 140 / (n - 1)) : 0;
  int y = 130 + (140 - dy * (n - 1)) / 2;
  for (int i = 0; i < n; i++, y += dy) {
    text(rows[i].label, CX - ROW_HALF, y, &FreeSans12pt7b, MUTED);
    text(rows[i].value, CX + ROW_HALF - textWidth(rows[i].value, &FreeSansBold12pt7b), y, &FreeSansBold12pt7b, rows[i].col);
  }

  if (flex.paStatus > 0) {
    char b[16]; snprintf(b, sizeof(b), "PA FAULT %X", (unsigned)(uint16_t)flex.paStatus);   // fault bits are 16-bit
    badge(CX, 306, b, WARN);
  } else if (flex.paStatus == 0) badge(CX, 306, "PA OK", OK_COL);
  else badge(CX, 306, flex.state == FLEX_TX ? "TX" : (flex.state == FLEX_RX ? "RX" : "STBY"),
             flex.state == FLEX_TX ? TX_COL : (flex.state == FLEX_RX ? RX_COL : PWR_COL));
  dots(SCREEN_HEALTH);
}

// ---- screen 4: how to reach the setup page ----
static void drawSetup(const UiStatus& st) {
  ring(CX, CY, 173, 1, DIM);
  textC("setup", CX, 66, &FreeSans9pt7b, MUTED);
  if (!st.wifiOk && st.apName[0]) {           // Wi-Fi setup network is on
    textC("Wi-Fi setup", CX, 102, &FreeSansBold12pt7b, TEXT);
    textC("On your phone, join Wi-Fi", CX, 132, &FreeSans9pt7b, TEXT);
    textC(st.apName, CX, 166, &FreeSansBold18pt7b, RX_COL);
    textC("then open", CX, 196, &FreeSans9pt7b, TEXT);
    textC("192.168.4.1", CX, 230, &FreeSansBold18pt7b, RX_COL);
    if (st.wifiSsid[0]) {
      char b[48]; snprintf(b, sizeof(b), "still trying %s", st.wifiSsid);
      if (textWidth(b, &FreeSans9pt7b) <= 230) textC(b, CX, 262, &FreeSans9pt7b, MUTED);
    } else textC("and choose your network", CX, 262, &FreeSans9pt7b, MUTED);
    textC("version " FW_VERSION, CX, 306, &FreeSans9pt7b, MUTED);
    dots(SCREEN_SETUP);
    return;
  }
  if (!st.wifiOk) {
    textC("No Wi-Fi", CX, 150, &FreeSansBold18pt7b, WARN);
    if (st.wifiSsid[0]) {
      textC("trying to join", CX, 190, &FreeSans9pt7b, MUTED);
      textC(st.wifiSsid, CX, 212, &FreeSans9pt7b, MUTED);
    }
    dots(SCREEN_SETUP);
    return;
  }
  textC("To choose your radio, open", CX, 104, &FreeSans9pt7b, TEXT);
  textC("a web browser and go to", CX, 126, &FreeSans9pt7b, TEXT);
  char url[40];
  snprintf(url, sizeof(url), "%s", st.ip.c_str());
  const GFXfont* f = textWidth(url, &FreeSansBold18pt7b) <= 300 ? &FreeSansBold18pt7b : &FreeSansBold12pt7b;
  textC(url, CX, 172, f, RX_COL);
  textC("or  sliceoled.local", CX, 200, &FreeSans12pt7b, MUTED);

  hline(220, 110, DIM);
  const char* rip = flexRadioIp();
  if (rip && rip[0]) {
    char buf[48];
    snprintf(buf, sizeof(buf), "%s", flex.nickname[0] ? flex.nickname : "radio");
    if (flex.model[0]) { strlcat(buf, "  ", sizeof(buf)); strlcat(buf, flex.model, sizeof(buf)); }
    textC(buf, CX, 248, &FreeSansBold12pt7b, TEXT);
    textC(rip, CX, 272, &FreeSans9pt7b, MUTED);
  } else {
    textC("no radio chosen yet", CX, 252, &FreeSansBold12pt7b, PWR_COL);
  }
  textC("version " FW_VERSION, CX, 306, &FreeSans9pt7b, MUTED);
  dots(SCREEN_SETUP);
}

// ---- public ----
bool uiInit() {
  Backlight_Init();
  Set_Backlight(0);
  ST77916_Init();
  gfx = new Canvas16(LCD_WIDTH, LCD_HEIGHT);
  if (!gfx->begin()) return false;
  gfx->fillScreen(BLACK);
  gfx->flush();
  Set_Backlight(BACKLIGHT_PERCENT);
  return true;
}

void uiSplash(const char* line1, const char* line2) {
  gfx->fillScreen(BLACK);
  ring(CX, CY, 173, 2, DIM);
  textC("SliceOled", CX, 160, &FreeSansBold18pt7b, TEXT);
  if (line1) textC(line1, CX, 200, &FreeSans9pt7b, MUTED);
  if (line2) textC(line2, CX, 224, &FreeSans9pt7b, MUTED);
  textC("version " FW_VERSION, CX, 290, &FreeSans9pt7b, DIM);
  gfx->flush();
}

// Hardware test screen: crosshair where the finger is, a ring where the last
// tap / long press landed, and the knob edge count.
void uiTouchTest(bool down, int x, int y, const char* last, int lx, int ly, long knobEdges, uint8_t chipId) {
  char buf[40];
  gfx->fillScreen(BLACK);
  ring(CX, CY, 178, 2, DIM);
  textC("Touch test", CX, 95, &FreeSansBold12pt7b, TEXT);
  snprintf(buf, sizeof(buf), chipId ? "chip ID 0x%02X" : "touch chip not found", chipId);
  textC(buf, CX, 122, &FreeSans9pt7b, chipId ? MUTED : WARN);
  if (last[0]) {
    ring(lx, ly, 22, 3, last[0] == 'L' ? PWR_COL : RX_COL);
    textC(last, CX, 250, &FreeSansBold12pt7b, last[0] == 'L' ? PWR_COL : RX_COL);
  }
  snprintf(buf, sizeof(buf), "knob edges %ld", knobEdges);
  textC(buf, CX, 280, &FreeSans9pt7b, MUTED);
  if (down) {
    gfx->drawFastHLine(x - 20, y, 41, TEXT);
    gfx->drawFastVLine(x, y - 20, 41, TEXT);
    snprintf(buf, sizeof(buf), "%d, %d", x, y);
    textC(buf, CX, 200, &FreeSansBold18pt7b, TEXT);
  }
  gfx->flush();
}

void uiDraw(int screen, const UiStatus& st) {
  gfx->fillScreen(BLACK);
  trackHealth();
  switch (screen) {
    case SCREEN_METERS:  drawMeters();    break;
    case SCREEN_HEALTH:  drawHealth();    break;
    case SCREEN_SETUP:   drawSetup(st);   break;
    default:
      if (vfoActive() && flex.state == FLEX_RX && flex.haveSlice) drawVfo();
      else {
        drawRadio(st);
        if (vfoActive()) ring(CX, CY, 177, 4, VFO_COL);   // transmitting: still in VFO mode, knob ignored
      }
      break;
  }
  gfx->flush();
}
