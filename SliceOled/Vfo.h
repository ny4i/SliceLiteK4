#pragma once
#include <Arduino.h>
#include "Touch.h"

// VFO mode: the knob tunes the slice shown, like a FlexControl.
// Tap the Radio screen to enter, tap the frequency to leave. Only when knob
// tuning is turned on on the setup page; otherwise taps do nothing.

void vfoBegin();                       // load the saved step size
bool vfoActive();
void vfoExit(const char* why);    // leave VFO mode (e.g. the screen changed)
bool vfoKnob(int32_t clicks);          // true if the knob was used for tuning (VFO mode on)
bool vfoTouch(const TouchEvent& ev, bool onRadioScreen);   // true if the screen should redraw
bool vfoLoop();                        // every loop: timeouts, following the radio; true = redraw

long long vfoShownHz();                // frequency to show: the target while tuning
uint32_t vfoStepHz();

// ---- On-screen buttons ----
// To add one: write an action function, then add a line to the table in
// Vfo.cpp. Buttons sit in slots around the edge of the screen in table order.
struct VfoButton {
  const char* (*label)();              // text on the button (may change, e.g. the step size)
  void (*action)();
  bool (*enabled)();                   // greyed out and ignored when false
};
int vfoButtonCount();
const VfoButton& vfoButton(int i);
void vfoButtonRect(int i, int& x, int& y, int& w, int& h);   // where button i is drawn
static const int VFO_EXIT_R = 85;      // a tap this close to the centre (the frequency) leaves VFO mode
