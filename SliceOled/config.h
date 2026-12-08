#pragma once
// ---- Settings you may want to change ----

// Screen brightness, 0-100.
#define BACKLIGHT_PERCENT  80

// Flip knob direction if turning clockwise goes the "wrong" way.
#define KNOB_REVERSED  false

// The K4 is a 100 W radio. The arc has a little headroom above rated output.
#define K4_POWER_FULL_SCALE_W  120

// K4 tuning is deferred; the first K4 build is meter-only.
#define ENABLE_RADIO_CONTROL  false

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
