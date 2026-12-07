#pragma once
// OPTIONAL. Copy this file to secrets.h (same folder) and fill in your details
// to build the Wi-Fi settings in. Without secrets.h the display starts its own
// "SliceOled-XXXX" Wi-Fi network for setup, and you choose your network from a
// phone. secrets.h is ignored by git, so your password stays on your computer.
// Note: the ESP32 only supports 2.4 GHz Wi-Fi.
const char* WIFI_SSID = "your-network-name";
const char* WIFI_PASS = "your-password";

// Optional: the IP address of your FlexRadio. Leave it as "" and either
//  - let the display pick the radio automatically (if it is the only one on your network), or
//  - choose it later on the display's web page (http://sliceoled.local/).
// Set it here if the radio is on a different subnet or VLAN than the display.
const char* FLEX_IP = "";
