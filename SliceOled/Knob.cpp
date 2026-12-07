// Knob decoder.
//
// Between clicks the knob rests with both pins high. A click takes it away
// from rest and back: on a normal quadrature encoder through all four pin
// states, on encoders that pulse one pin per direction just that pin. Either
// way, the pin that drops first gives the direction, and the click counts when
// the knob is back at rest. Contact bounce is ignored: a trip away from rest
// shorter than MIN_AWAY_US doesn't count, and nothing new starts for
// LOCKOUT_US after a click (the contacts settling as they close).
//
// Both pins interrupt on every edge.

#include "Knob.h"
#include "config.h"

#define PIN_ENC_A 8
#define PIN_ENC_B 7

static const uint8_t  REST        = 3;      // A high, B high (measured with the TOUCH_TEST build)
static const uint32_t MIN_AWAY_US = 300;    // shorter trips away from rest are bounce
static const uint32_t LOCKOUT_US  = 3000;   // after a click, ignore the contacts settling

static volatile uint8_t state = REST;
static volatile int8_t dir = 0;             // direction of the trip in progress, 0 = none
static volatile uint32_t leftUs = 0, clickUs = 0;
static volatile int32_t clicks = 0;
static volatile uint32_t lastClickMs = 0;
static volatile uint16_t gapMs = 0xFFFF;

static void IRAM_ATTR onEdge() {
  uint8_t now = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  if (now == state) return;
  uint8_t prev = state;
  state = now;
  uint32_t t = micros();

  if (prev == REST) {                       // leaving rest: which pin dropped?
    if (t - clickUs < LOCKOUT_US) { dir = 0; return; }
    dir = (now == (REST & ~2)) ? 1 : (now == (REST & ~1)) ? -1 : 0;   // A first = +1, B first = -1
    leftUs = t;
    return;
  }
  if (now != REST) return;                  // still on the way round
  if (dir && t - leftUs >= MIN_AWAY_US) {   // back at rest: one click
    clicks += dir;
    clickUs = t;
    uint32_t ms = millis();
    uint32_t g = ms - lastClickMs;
    gapMs = g > 0xFFFE ? 0xFFFF : (uint16_t)g;
    lastClickMs = ms;
  }
  dir = 0;
}

void knobBegin() {
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  delay(2);                                 // let the pull-ups charge the lines
  state = (digitalRead(PIN_ENC_A) << 1) | digitalRead(PIN_ENC_B);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), onEdge, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), onEdge, CHANGE);
}

int32_t knobTake() {
  noInterrupts();
  int32_t n = clicks;
  clicks = 0;
  interrupts();
  return KNOB_REVERSED ? -n : n;
}

uint32_t knobLastClickMs() { return lastClickMs; }

uint16_t knobClickGapMs() {
  // A gap measured long ago doesn't describe the current turn.
  return (millis() - lastClickMs > 300) ? 0xFFFF : gapMs;
}
