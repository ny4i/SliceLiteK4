#include "K4.h"
#include "K4Protocol.h"
#include "config.h"

#include <WiFi.h>
#include <WiFiUdp.h>
#include <string.h>

K4Info k4;
uint32_t k4ResponseCount = 0;

namespace {
   WiFiClient client;
   WiFiUDP discovery;
   K4Protocol protocol;
   K4Found found[8];
   char radioIp[16] = "";
   char response[129] = "";
   size_t responseLength = 0;
   bool udpStarted = false;
   bool autoPicked = false;
   uint32_t lastFind = 0, lastConnect = 0, lastPoll = 0, lastPing = 0, lastReply = 0;

   bool sameIp(const char* left, const char* right) {
      return strcmp(left, right) == 0;
   }

   void setState(K4State state) {
      k4.state = state;
   }

   void copyReading() {
      const K4Reading& value = protocol.reading();
      k4.haveSlice = value.haveFrequency;
      k4.sliceLetter = value.vfoLetter;
      k4.powerFullScaleW = K4_POWER_FULL_SCALE_W;
      k4.freqMHz = value.frequencyMHz;
      strlcpy(k4.mode, value.mode, sizeof(k4.mode));
      k4.sDbm = value.haveSignal ? value.signalDbm : NAN;
      k4.sZeroBars = value.signalZeroBars;
      k4.fwdW = value.haveTxMeters ? value.forwardWatts : NAN;
      k4.swr = value.haveTxMeters ? value.swr : NAN;
      k4.alcBars = value.haveTxMeters ? value.alcBars : NAN;
      k4.compDb = value.haveTxMeters ? value.compressionDb : NAN;
      k4.supplyV = value.supplyV;
      k4.paTempC = value.paTempC;
      k4.lpaTempC = value.lpaTempC;
      setState(value.haveFrequency ? (value.transmitting ? K4_TX : K4_RX) : K4_NO_API);
   }

   void listenDiscovery() {
      int bytes = discovery.parsePacket();
      while (bytes > 0) {
         char packet[256];
         int count = discovery.read(packet, sizeof(packet) - 1);
         packet[count > 0 ? count : 0] = 0;
         K4DiscoveryReply reply;
         String sender = discovery.remoteIP().toString();
         if (K4Protocol::parseDiscovery(packet, sender.c_str(), reply)) {
            int slot = -1;
            for (int index = 0; index < 8; index++) {
               if (found[index].seenMs && strcmp(found[index].serial, reply.serial) == 0) {
                  slot = index;
                  break;
               }
               if (slot < 0 && (!found[index].seenMs || millis() - found[index].seenMs > 20000)) {
                  slot = index;
               }
            }
            if (slot >= 0) {
               K4Found& entry = found[slot];
               strlcpy(entry.ip, reply.addresses[0], sizeof(entry.ip));
               strlcpy(entry.model, strcmp(reply.rigType, "k4z") == 0 ? "K4 Zero" : "K4", sizeof(entry.model));
               strlcpy(entry.nickname, "Elecraft", sizeof(entry.nickname));
               strlcpy(entry.serial, reply.serial, sizeof(entry.serial));
               entry.seenMs = millis();
            }
         }
         bytes = discovery.parsePacket();
      }
   }

   void handleResponse() {
      response[responseLength] = 0;
      if (protocol.accept(response)) {
         k4ResponseCount++;
         k4.responseMillis = millis();
         copyReading();
      }
      responseLength = 0;
   }

   void resetConnection() {
      client.stop();
      protocol.reset();
      responseLength = 0;
      k4.haveSlice = false;
      k4.sZeroBars = false;
      k4.sDbm = k4.fwdW = k4.swr = k4.alcBars = k4.compDb = NAN;
      k4.supplyV = k4.paTempC = k4.lpaTempC = NAN;
      setState(WiFi.status() != WL_CONNECTED ? K4_NO_WIFI : (radioIp[0] ? K4_OFF : K4_NO_RADIO));
   }
}

void k4Begin() {
   if (!udpStarted) {
      udpStarted = discovery.begin(9100);
   }
   setState(radioIp[0] ? K4_CHECKING : K4_NO_RADIO);
   lastConnect = 0;
}

void k4SetRadio(const char* ip, bool automatic) {
   if (!ip) {
      ip = "";
   }
   if (sameIp(radioIp, ip)) {
      autoPicked = automatic;
      return;
   }
   strlcpy(radioIp, ip, sizeof(radioIp));
   autoPicked = automatic;
   resetConnection();
   lastConnect = 0;
}

const char* k4RadioIp() { return radioIp; }
bool k4RadioAutoPicked() { return autoPicked; }

int k4FoundCount() {
   int count = 0;
   for (const K4Found& item : found) {
      if (item.seenMs && millis() - item.seenMs <= 20000) {
         count++;
      }
   }
   return count;
}

const K4Found* k4Found(int index) {
   for (const K4Found& item : found) {
      if (item.seenMs && millis() - item.seenMs <= 20000) {
         if (index-- == 0) {
            return &item;
         }
      }
   }
   return nullptr;
}

void k4WifiLost() {
   resetConnection();
   discovery.stop();
   udpStarted = false;
}

bool k4Loop() {
   K4State before = k4.state;
   uint32_t now = millis();
   if (WiFi.status() != WL_CONNECTED) {
      setState(K4_NO_WIFI);
      return before != k4.state;
   }
   if (udpStarted) {
      listenDiscovery();
      if (now - lastFind >= 5000 || lastFind == 0) {
         discovery.beginPacket(IPAddress(255, 255, 255, 255), 9100);
         discovery.write(reinterpret_cast<const uint8_t*>("findk4"), 6);
         discovery.endPacket();
         lastFind = now;
      }
   }
   if (!radioIp[0] && k4FoundCount() == 1 && now > 2000) {
      const K4Found* only = k4Found(0);
      if (only) {
         k4SetRadio(only->ip, true);
      }
   }
   if (!radioIp[0]) {
      setState(K4_NO_RADIO);
      return before != k4.state;
   }
   if (!client.connected()) {
      if (lastConnect && now - lastConnect < 3000) {
         setState(K4_OFF);
         return before != k4.state;
      }
      lastConnect = now;
      IPAddress ip;
      if (!ip.fromString(radioIp) || !client.connect(ip, 9200, 1000)) {
         setState(K4_OFF);
         return before != k4.state;
      }
      protocol.reset();
      responseLength = 0;
      client.print(K4Protocol::startupCommands());
      lastReply = lastPoll = lastPing = now;
      setState(K4_NO_API);
   }
   while (client.available()) {
      int next = client.read();
      if (next == ';') {
         handleResponse();
         lastReply = now;
      } else if (next >= 32 && next <= 126 && responseLength < sizeof(response) - 1) {
         response[responseLength++] = static_cast<char>(next);
      } else {
         responseLength = 0;
      }
   }
   if (now - lastPoll >= 500) {
      client.print(K4Protocol::pollCommands());
      lastPoll = now;
   }
   if (now - lastPing >= 1000) {
      client.print(K4Protocol::keepaliveCommand());
      lastPing = now;
   }
   if (now - lastReply > 10000) {
      resetConnection();
   }
   return before != k4.state || k4.responseMillis == now;
}

bool k4CanTune() { return false; }
bool k4SliceLocked() { return false; }
void k4TuneTo(double) {}
bool k4TuneBusy() { return false; }
bool k4NextSlice() { return false; }
int k4OpenSlices() { return 1; }
const char* k4ControlError() { return ""; }
