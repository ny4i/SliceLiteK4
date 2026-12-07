#pragma once
#include <Arduino.h>

// CST816 capacitive touch on the Waveshare ESP32-S3-Knob-Touch-LCD-1.8.
// Wired straight to the ESP32-S3: I2C SDA 11, SCL 12, interrupt 9, reset 10,
// address 0x15 (from the MeteoPlaneRadar port of this board; confirmed with
// the TOUCH_TEST build in config.h).

enum TouchKind { TOUCH_NONE = 0, TOUCH_TAP, TOUCH_LONG };

struct TouchEvent {
  TouchKind kind = TOUCH_NONE;
  int x = 0, y = 0;          // screen pixels, same orientation as the display (0..359)
};

bool touchBegin();           // true if the chip answered
uint8_t touchChipId();       // register 0xA7, 0 if it never answered
bool touchPoll(TouchEvent& ev);   // call every loop; true when a tap or long press is ready

// For the test build: the last raw reading.
struct TouchRaw { bool down; int rawX, rawY, x, y; };
TouchRaw touchRaw();
