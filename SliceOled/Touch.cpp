// CST816 touch: turns the raw finger position into debounced taps and long presses.
//
// The chip is polled every 20 ms over I2C (a 5-byte read takes ~0.2 ms at
// 400 kHz), so nothing here blocks the display. It may doze between touches
// and not answer I2C then; that just reads as "no finger".

#include "Touch.h"
#include "Display_ST77916.h"
#include <Wire.h>

#define TOUCH_SDA   11
#define TOUCH_SCL   12
#define TOUCH_INT    9
#define TOUCH_RST   10
#define TOUCH_ADDR  0x15

static const uint32_t POLL_MS       = 20;
static const uint32_t TAP_MAX_MS    = 400;   // shorter than this and not moved: a tap
static const uint32_t LONG_MS       = 700;   // held this long and not moved: a long press
static const int      MOVE_MAX_PX   = 30;    // more movement than this is a swipe: ignored
static const int      RELEASE_POLLS = 2;     // no finger this many polls in a row = lifted
static const int      ROUND_R       = 178;   // touches outside the round glass are ignored

static bool ok = false;
static uint8_t chipId = 0;
static uint32_t lastPoll = 0;
static TouchRaw raw = {false, 0, 0, 0, 0};

// Gesture tracking
static bool down = false, longSent = false;
static int upCount = 0;
static uint32_t downMs = 0;
static int downX = 0, downY = 0, xl = 0, yl = 0;

static bool readRegs(uint8_t reg, uint8_t* buf, size_t n) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)TOUCH_ADDR, (uint8_t)n) != n) return false;
  for (size_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

bool touchBegin() {
  Wire.begin(TOUCH_SDA, TOUCH_SCL, 400000);
  Wire.setTimeOut(5);                       // never hang the loop on a dozing chip
  pinMode(TOUCH_RST, OUTPUT);
  digitalWrite(TOUCH_RST, LOW);
  delay(10);
  digitalWrite(TOUCH_RST, HIGH);
  delay(50);                                // chip boot time after reset
  pinMode(TOUCH_INT, INPUT_PULLUP);
  uint8_t id = 0;
  ok = readRegs(0xA7, &id, 1);
  chipId = ok ? id : 0;
  return ok;
}

uint8_t touchChipId() { return chipId; }
TouchRaw touchRaw() { return raw; }

bool touchPoll(TouchEvent& ev) {
  ev = TouchEvent();
  uint32_t now = millis();
  if (now - lastPoll < POLL_MS) return false;
  lastPoll = now;

  // Register 0x02: finger count, then X high/low, Y high/low (12-bit each).
  uint8_t b[5];
  bool finger = false;
  if (readRegs(0x02, b, sizeof(b)) && (b[0] & 0x0F) > 0) {
    raw.rawX = ((b[1] & 0x0F) << 8) | b[2];
    raw.rawY = ((b[3] & 0x0F) << 8) | b[4];
    // The panel is drawn mirrored both ways (see Display_ST77916.cpp), so the
    // touch coordinates are flipped to match what is on the screen.
    raw.x = (LCD_WIDTH - 1) - raw.rawX;
    raw.y = (LCD_HEIGHT - 1) - raw.rawY;
    int dx = raw.x - LCD_WIDTH / 2, dy = raw.y - LCD_HEIGHT / 2;
    finger = dx * dx + dy * dy <= ROUND_R * ROUND_R;
  }
  raw.down = finger;

  if (finger) {
    upCount = 0;
    if (!down) {                            // finger just landed
      down = true; longSent = false;
      downMs = now;
      downX = raw.x; downY = raw.y;
    }
    xl = raw.x; yl = raw.y;
    bool still = abs(xl - downX) <= MOVE_MAX_PX && abs(yl - downY) <= MOVE_MAX_PX;
    if (!longSent && still && now - downMs >= LONG_MS) {
      longSent = true;                      // fire once, while still held
      ev.kind = TOUCH_LONG; ev.x = downX; ev.y = downY;
      return true;
    }
    return false;
  }

  if (down && ++upCount >= RELEASE_POLLS) { // finger lifted
    down = false;
    uint32_t held = now - downMs - (RELEASE_POLLS - 1) * POLL_MS;
    bool still = abs(xl - downX) <= MOVE_MAX_PX && abs(yl - downY) <= MOVE_MAX_PX;
    if (!longSent && still && held < TAP_MAX_MS) {
      ev.kind = TOUCH_TAP; ev.x = downX; ev.y = downY;
      return true;
    }
  }
  return false;
}
