#pragma once
#include <Arduino.h>

// Rotary encoder on GPIO 8 (A) and 7 (B), no push button.
// Both pins are watched; a click counts when the knob is back at rest.

void knobBegin();
int32_t knobTake();          // clicks turned since the last call (+ = clockwise, honours KNOB_REVERSED)
uint32_t knobLastClickMs();  // millis() of the most recent click
uint16_t knobClickGapMs();   // time between the last two clicks (for tuning speed-up), 0xFFFF if slow
