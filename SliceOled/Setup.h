#pragma once
// Web setup page: pick a discovered radio or type its IP. The choice is kept
// in flash and survives restarts. Open http://sliceoled.local/ or the
// display's IP address (shown on the Setup screen).

#define SETUP_HOSTNAME "sliceoled"

void setupLoadRadio(const char* defaultIp);   // at boot: saved IP, else defaultIp
void setupBegin();                            // after Wi-Fi connects (safe to repeat)
void setupLoop();                             // every loop
