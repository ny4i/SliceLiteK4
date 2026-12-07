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
  float compDb = NAN;         // speech processor (COMPPEAK), dB as the radio reports it

  // Radio health (NAN / -1 when the radio does not report it)
  float supplyV = NAN;        // +13.8A: input voltage at the PA (sags on transmit)
  float supplyCpuV = NAN;     // +13.8B: input voltage at the CPU
  float paAmps = NAN;         // PA current
  float paTempC = NAN;        // PA temperature
  float fetTempC = NAN;       // hotter of the PA FETs (Aurora)
  float fanRpm = NAN;         // main fan
  int paStatus = -1;          // PA fault bits, 0 = OK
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

// ---- Radio control (only when knob tuning is turned on; see Setup.h) ----
// Everything here acts on the slice shown on the Radio screen. Nothing is sent
// while transmitting, to a locked slice, or when control is turned off.
bool flexCanTune();               // receiving, a slice is shown, not locked, control enabled
bool flexSliceLocked();           // the shown slice is locked in SmartSDR
void flexTuneTo(double mhz);      // newest target wins; sent at most 20 times a second
bool flexTuneBusy();              // a target is still waiting to be sent or confirmed
bool flexNextSlice();             // move to the next open slice and make it active
int flexOpenSlices();             // how many slices are open
const char* flexControlError();   // short message from the last refused command, "" after 3 s
