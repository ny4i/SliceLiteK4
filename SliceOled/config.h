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

// ---- Knob tuning (VFO mode), like a FlexControl ----
// true (the default): knob tuning can be turned on with the "Knob tuning"
// switch on the display's web setup page. It starts OFF, and while it is off
// SliceOled is a read-only display that never sends the radio anything that
// changes it. When it is on, tap the Radio screen to enter VFO mode and the
// knob tunes the slice shown; the only commands it can send are "slice tune"
// and "slice set <n> active=1".
// false: a strictly read-only build; the setup page can't turn tuning on.
#define ENABLE_RADIO_CONTROL  true

// Leave VFO mode after this many seconds without a knob turn or tap.
#define VFO_IDLE_TIMEOUT_S  20

// Tuning speed-up: while the knob spins with clicks closer together than
// these on average (milliseconds), each click moves 5x or 25x the step.
// A slow turn is always 1x.
#define VFO_ACCEL_5X_MS   40
#define VFO_ACCEL_25X_MS  20

// ---- Hardware test (leave false) ----
// true: a test build that shows where the screen is touched and prints touch
// positions, taps, long presses and knob edge counts to the serial monitor
// (115200 baud). The radio and Wi-Fi are not started.
#define TOUCH_TEST  false
