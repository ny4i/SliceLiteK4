#pragma once
// ---- Settings you may want to change ----

// Screen brightness, 0-100.
#define BACKLIGHT_PERCENT  80

// Flip knob direction if turning clockwise goes the "wrong" way.
#define KNOB_REVERSED  false

// Full scale of the TX power arc in watts. 0 = automatic from the radio's serial
// number: a 500 W Aurora (third group 051x / 052x) gets 600 W, every other
// (100 W) radio gets 120 W, so full power sits just below the top of the scale.
#define FLEX_POWER_FULL_SCALE_W  0

// Local UDP port the radio sends meter data to. Change only if something else
// on the display's network already uses it.
#define FLEX_METER_PORT  4993
