#pragma once
// Web setup page: pick a discovered radio or type its IP. The choice is kept
// in flash and survives restarts. Open http://sliceoled.local/ or the
// display's IP address (shown on the Setup screen).

#define SETUP_HOSTNAME "sliceoled"

void setupLoadRadio(const char* defaultIp);   // at boot: saved IP, else defaultIp
void setupBegin();                            // after Wi-Fi connects (safe to repeat)
void setupLoop();                             // every loop

// Wi-Fi details: saved on the display from the web page, else the ones built in
// from secrets.h. With neither, the display starts its own setup network.
void setupLoadWifi(const char* fwSsid, const char* fwPass);   // at boot
bool setupHaveWifi();
bool setupTakeJoinRequest();                  // true once after new details are saved on the page
const char* setupWifiSsid();
const char* setupWifiPass();
void setupStartAp();                          // open "SliceOled-XXXX" network + captive setup page
void setupStopAp();
bool setupApActive();
const char* setupApName();
