#pragma once
#include <Arduino.h>

enum Screen { SCREEN_RADIO = 0, SCREEN_METERS, SCREEN_HEALTH, SCREEN_SETUP, SCREEN_COUNT };

struct UiStatus {
  bool wifiOk;
  String ip;
  const char* radioIp;
};

bool uiInit();                                   // display + backlight
void uiSplash(const char* line1, const char* line2);
void uiDraw(int screen, const UiStatus& st);
