#pragma once

#include <stddef.h>
#include <stdint.h>

// The K4 wire decoder has no Arduino, socket, clock or display dependency.
// Both the desktop runner and the ESP32 transport use these types.
struct K4Reading {
   bool transmitting;
   bool haveFrequency;
   bool haveSignal;
   bool signalZeroBars;
   bool haveTxMeters;
   double frequencyMHz;
   float signalDbm;
   float forwardWatts;
   float swr;
   float alcBars;
   float compressionDb;
   float supplyV;
   float paTempC;
   float lpaTempC;
   char vfoLetter;
   char mode[12];
};

struct K4DiscoveryReply {
   char rigType[4];
   char serial[16];
   char addresses[4][16];
   uint8_t addressCount;
};

class K4Protocol {
   public:
      K4Protocol();
      void reset();
      bool accept(const char* response);
      const K4Reading& reading() const;

      // The sender is preferred when a K4 Zero lists both network adapters.
      static bool parseDiscovery(const char* response, const char* senderIp,
                                 K4DiscoveryReply& result);
      static const char* startupCommands();
      static const char* pollCommands();
      static const char* keepaliveCommand();

   private:
      K4Reading current;
      char dataMode;
      char modeCode;
      double frequencyA;
      double frequencyB;
      bool haveA;
      bool haveB;
      bool split;
      bool receiveB;
      int signalBars;
      void selectFrequency();
      void setMode(char code);
};
