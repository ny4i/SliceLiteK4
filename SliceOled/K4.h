#pragma once

#include <Arduino.h>
#include <math.h>

enum K4State {
   K4_NO_WIFI,
   K4_CHECKING,
   K4_OFF,
   K4_NO_API,
   K4_STANDBY,
   K4_RX,
   K4_TX,
   K4_NO_RADIO
};

struct K4Found {
   char ip[16] = "";
   char model[16] = "K4";
   char nickname[32] = "";
   char callsign[16] = "";
   char serial[24] = "";
   char status[16] = "Available";
   char stations[48] = "";
   uint32_t seenMs = 0;
};

struct K4Info {
   K4State state = K4_CHECKING;
   char model[16] = "K4";
   char nickname[24] = "Elecraft";
   char station[24] = "";
   float powerFullScaleW = 120;
   bool haveSlice = false;
   char sliceLetter = 'A';
   char mode[12] = "";
   double freqMHz = 0;
   float sDbm = NAN;
   bool sZeroBars = false;
   float fwdW = NAN;
   float swr = NAN;
   float alcBars = NAN;
   float compDb = NAN;
   float supplyV = NAN;
   float paAmps = NAN;
   float paTempC = NAN;
   float fetTempC = NAN;
   float fanRpm = NAN;
   int paStatus = -1;
   uint32_t responseMillis = 0;
};

extern K4Info k4;
extern uint32_t k4ResponseCount;

void k4Begin();
void k4SetRadio(const char* ip, bool automatic = false);
const char* k4RadioIp();
bool k4RadioAutoPicked();
int k4FoundCount();
const K4Found* k4Found(int index);
void k4WifiLost();
bool k4Loop();

// VFO controls are unavailable in the first K4 read-only build.
bool k4CanTune();
bool k4SliceLocked();
void k4TuneTo(double mhz);
bool k4TuneBusy();
bool k4NextSlice();
int k4OpenSlices();
const char* k4ControlError();
