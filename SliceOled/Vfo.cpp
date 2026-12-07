// VFO mode: tuning the radio from the knob, with a few touch buttons.
//
// The display always shows the target frequency at once; Flex.cpp sends it
// to the radio in the background (newest only, at most 20 a second). When
// the knob has been still for a moment, the radio's own frequency becomes the
// starting point again, so tuning from SmartSDR, Maestro or CAT isn't fought.

#include "Vfo.h"
#include "Flex.h"
#include "Knob.h"
#include "config.h"
#include "Setup.h"
#include "Display_ST77916.h"
#include <Preferences.h>

static bool active = false;
static uint32_t lastUseMs = 0;         // last knob click or tap (idle timeout)
static uint32_t lastKnobMs = 0;
static long long targetHz = 0;
static bool haveTarget = false;

// ---- step size ----
static const uint32_t STEPS[] = {10, 100, 1000, 5000, 10000};
static const int NSTEPS = sizeof(STEPS) / sizeof(STEPS[0]);
static int stepIdx = 1;                // 100 Hz until a choice is saved

static void saveStep() {
  Preferences p;
  if (p.begin("sliceoled", false)) { p.putUChar("vfostep", stepIdx); p.end(); }
}

void vfoBegin() {
  Preferences p;
  if (p.begin("sliceoled", true)) {
    int v = p.getUChar("vfostep", stepIdx);
    if (v >= 0 && v < NSTEPS) stepIdx = v;
    p.end();
  }
}

uint32_t vfoStepHz() { return STEPS[stepIdx]; }
bool vfoActive() { return active; }

static void enter() {
  active = true;
  lastUseMs = millis();
  haveTarget = false;
  Serial.println("VFO: on");
}

static void leave(const char* why) {
  if (!active) return;
  active = false;
  Serial.printf("VFO: off (%s)\n", why);
}
void vfoExit(const char* why) { leave(why); }

// ---- buttons ----
static char stepLabel[12];
static const char* lblStep() {
  uint32_t s = vfoStepHz();
  if (s >= 1000) snprintf(stepLabel, sizeof(stepLabel), "%lu kHz", (unsigned long)(s / 1000));
  else snprintf(stepLabel, sizeof(stepLabel), "%lu Hz", (unsigned long)s);
  return stepLabel;
}
static void actStep() { stepIdx = (stepIdx + 1) % NSTEPS; saveStep(); haveTarget = false; }
static bool always() { return true; }

static const char* lblSlice() { return "SLICE"; }
static void actSlice() { if (flexNextSlice()) haveTarget = false; }
static bool canSlice() { return flexOpenSlices() > 1; }

static const char* lblExit() { return "EXIT"; }
static void actExit() { leave("EXIT"); }

static const VfoButton BUTTONS[] = {
  {lblStep,  actStep,  always},
  {lblSlice, actSlice, canSlice},
  {lblExit,  actExit,  always},
};
static const int NBUTTONS = sizeof(BUTTONS) / sizeof(BUTTONS[0]);

int vfoButtonCount() { return NBUTTONS; }
const VfoButton& vfoButton(int i) { return BUTTONS[i]; }

// Slots around the lower edge, inside the round glass: the first at the
// bottom centre, then alternating left and right, climbing up the sides.
static const float SLOT_DEG[] = {180, 140, 220, 100, 260};   // clockwise from the top
static const int SLOT_R = 128, BTN_W = 78, BTN_H = 38;

void vfoButtonRect(int i, int& x, int& y, int& w, int& h) {
  float a = SLOT_DEG[i % (int)(sizeof(SLOT_DEG) / sizeof(SLOT_DEG[0]))] * DEG_TO_RAD;
  int cx = LCD_WIDTH / 2 + lroundf(SLOT_R * sinf(a));
  int cy = LCD_HEIGHT / 2 - lroundf(SLOT_R * cosf(a));
  w = BTN_W; h = BTN_H;
  x = cx - w / 2; y = cy - h / 2;
}

// ---- input ----
bool vfoKnob(int32_t clicks) {
  if (!active) return false;
  if (clicks == 0) return true;
  lastUseMs = millis();
  if (!flexCanTune()) {                          // TX or locked: the knob does nothing
    static uint32_t lastWhy = 0;
    if (millis() - lastWhy > 1000) {
      lastWhy = millis();
      Serial.printf("VFO: knob ignored (state %d, locked %d)\n", flex.state, flexSliceLocked());
    }
    return true;
  }
  if (!haveTarget) { targetHz = llround(flex.freqMHz * 1e6); haveTarget = true; }
  // Speed-up: a steady fast spin moves further. The time between clicks is
  // averaged, so one quick pair of clicks doesn't suddenly jump 5 steps.
  static float avgGapMs = 100;
  uint16_t gap = knobClickGapMs();
  if (gap == 0xFFFF) avgGapMs = 100;             // starting a new turn
  else avgGapMs = avgGapMs * 0.6f + gap * 0.4f;
  int mult = avgGapMs < VFO_ACCEL_25X_MS ? 25 : (avgGapMs < VFO_ACCEL_5X_MS ? 5 : 1);
  long long step = vfoStepHz();
  long long snapped = (targetHz + (clicks > 0 ? step - 1 : 0)) / step * step;   // onto the step grid, in the turn direction
  if (snapped != targetHz) { targetHz = snapped; clicks += clicks > 0 ? -1 : 1; }
  targetHz += (long long)clicks * step * mult;
  if (targetHz < 10000) targetHz = 10000;
  lastKnobMs = millis();
  flexTuneTo(targetHz / 1e6);
  return true;
}

bool vfoTouch(const TouchEvent& ev, bool onRadioScreen) {
  if (!ENABLE_RADIO_CONTROL || !setupRadioControl() || ev.kind != TOUCH_TAP) return false;
  if (!active) {
    if (onRadioScreen && flex.state == FLEX_RX && flex.haveSlice) { enter(); return true; }
    return false;
  }
  lastUseMs = millis();
  for (int i = 0; i < NBUTTONS; i++) {
    int x, y, w, h;
    vfoButtonRect(i, x, y, w, h);
    if (ev.x >= x - 6 && ev.x < x + w + 6 && ev.y >= y - 6 && ev.y < y + h + 6) {   // a little slack for fingers
      if (BUTTONS[i].enabled()) BUTTONS[i].action();
      return true;
    }
  }
  int dx = ev.x - LCD_WIDTH / 2, dy = ev.y - LCD_HEIGHT / 2;
  if (dx * dx + dy * dy < VFO_EXIT_R * VFO_EXIT_R) leave("tap on frequency");
  return true;
}

bool vfoLoop() {
  if (!active) return false;
  uint32_t now = millis();
  if (!setupRadioControl()) { leave("knob tuning turned off"); return true; }
  if (flex.state == FLEX_TX) { lastUseMs = now; return false; }   // stay in VFO mode through a transmission
  if (flex.state != FLEX_RX || !flex.haveSlice) { leave("radio can't tune"); return true; }
  if (now - lastUseMs > VFO_IDLE_TIMEOUT_S * 1000UL) { leave("idle"); return true; }
  // Knob still and nothing waiting to go out: follow the radio again.
  if (haveTarget && !flexTuneBusy() && now - lastKnobMs > 300) haveTarget = false;
  return false;
}

long long vfoShownHz() {
  return haveTarget ? targetHz : llround(flex.freqMHz * 1e6);
}
