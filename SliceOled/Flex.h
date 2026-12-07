#pragma once
#include <Arduino.h>

// What the radio is doing, as far as the display is concerned.
enum FlexState {
  FLEX_NO_WIFI = 0,   // display has no network
  FLEX_CHECKING,      // just started, no ping answer yet
  FLEX_OFF,           // radio does not answer ping
  FLEX_NO_API,        // answers ping but refuses the API connection (booting?)
  FLEX_STANDBY,       // connected, but no SmartSDR / operator on the radio
  FLEX_RX,            // operator connected, receiving
  FLEX_TX,            // transmitting
  FLEX_NO_RADIO       // no radio chosen yet (set one on the web page)
};

// A radio heard on the network through its discovery broadcast.
struct FlexFound {
  char ip[16];
  char model[16];
  char nickname[32];
  char callsign[16];
  char serial[24];
  char status[16];       // Available / In_Use ...
  char stations[48];     // SmartSDR station names connected to it
  uint32_t seenMs;       // 0 = empty slot
};
static const int FLEX_MAX_FOUND = 8;

struct FlexInfo {
  FlexState state = FLEX_CHECKING;
  char model[16] = "";        // e.g. AU-520
  char nickname[24] = "";
  char station[24] = "";      // SmartSDR station name of the operator, if known
  float powerFullScaleW = 120;   // TX power meter full scale: 600 W for an Aurora, else 120 W

  // Slice shown on the screen (the active slice; the TX slice while transmitting)
  bool haveSlice = false;
  char sliceLetter = 'A';
  char mode[8] = "";
  double freqMHz = 0;

  // Latest meter values (NAN until first seen)
  float sDbm = NAN;           // S-meter of the shown slice, dBm
  float fwdW = NAN;           // forward power, watts
  float swr = NAN;
  float micDb = NAN;          // mic level, dBFS (average)
  float micPeakDb = NAN;      // mic level, dBFS (peak)
  uint32_t meterMillis = 0;   // when meters last arrived
};

extern FlexInfo flex;
extern uint32_t flexPktCount, flexPktBad;   // meter UDP packets received / rejected

void flexBegin();                 // call after Wi-Fi comes up (safe to repeat)
void flexSetRadio(const char* ip, bool automatic = false);   // "" = none; may change at any time
const char* flexRadioIp();
bool flexRadioAutoPicked();       // true if chosen automatically as the only radio found
int flexFoundCount();             // radios heard in the last 20 s
const FlexFound* flexFound(int i);
void flexWifiLost();
bool flexLoop();                  // call every loop; true if something changed
