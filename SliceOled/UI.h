#pragma once
#include <Arduino.h>

enum Screen { SCREEN_RADIO = 0, SCREEN_METERS, SCREEN_HEALTH, SCREEN_SETUP, SCREEN_COUNT };

struct UiStatus {
  bool wifiOk;
  String ip;
  const char* radioIp;
  const char* apName;            // "" unless the Wi-Fi setup network is on
  const char* wifiSsid;          // network it is trying to join ("" if none set)
};

bool uiInit();                                   // display + backlight
void uiSplash(const char* line1, const char* line2);
void uiDraw(int screen, const UiStatus& st);
void uiTouchTest(bool down, int x, int y, const char* last, int lx, int ly, long knobEdges, uint8_t chipId);
