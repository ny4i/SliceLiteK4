#include "K4Protocol.h"

#include <ctype.h>
#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
   bool digits(const char* value, size_t length) {
      for (size_t index = 0; index < length; index++) {
         if (!isdigit(static_cast<unsigned char>(value[index]))) {
            return false;
         }
      }
      return true;
   }

   bool ipv4(const char* value) {
      if (!value || !*value) {
         return false;
      }
      int parts = 0;
      const char* cursor = value;
      while (*cursor) {
         if (parts == 4 || !isdigit(static_cast<unsigned char>(*cursor))) {
            return false;
         }
         int octet = 0;
         int width = 0;
         while (isdigit(static_cast<unsigned char>(*cursor))) {
            octet = octet * 10 + *cursor - '0';
            cursor++;
            width++;
            if (width > 3 || octet > 255) {
               return false;
            }
         }
         parts++;
         if (*cursor == '.') {
            cursor++;
            if (!*cursor) {
               return false;
            }
         } else if (*cursor) {
            return false;
         }
      }
      return parts == 4;
   }

   bool sameAddress(const char* left, const char* right) {
      return left && right && strcmp(left, right) == 0;
   }

   bool readFloatField(const char* fields, size_t length, const char* key, float& value) {
      const size_t keyLength = strlen(key);
      const char* end = fields + length;
      for (const char* token = fields; token < end;) {
         const char* comma = static_cast<const char*>(memchr(token, ',', end - token));
         const char* tokenEnd = comma ? comma : end;
         if (tokenEnd - token > static_cast<ptrdiff_t>(keyLength + 1) &&
             strncmp(token, key, keyLength) == 0 && token[keyLength] == ':') {
            const char* number = token + keyLength + 1;
            char* parsedEnd = nullptr;
            const float parsed = strtof(number, &parsedEnd);
            if (parsedEnd != number && parsedEnd == tokenEnd && std::isfinite(parsed)) {
               value = parsed;
               return true;
            }
            return false;
         }
         token = comma ? comma + 1 : end;
      }
      return false;
   }
}

K4Protocol::K4Protocol() {
   reset();
}

void K4Protocol::reset() {
   current = {};
   current.signalDbm = NAN;
   current.forwardWatts = NAN;
   current.swr = NAN;
   current.alcBars = NAN;
   current.compressionDb = NAN;
   current.supplyV = NAN;
   current.paTempC = NAN;
   current.lpaTempC = NAN;
   dataMode = '0';
   modeCode = '0';
   frequencyA = frequencyB = 0;
   haveA = haveB = split = receiveB = false;
   signalBars = -1;
   current.vfoLetter = 'A';
}

const K4Reading& K4Protocol::reading() const {
   return current;
}

void K4Protocol::selectFrequency() {
   const bool useB = current.transmitting && split ? !receiveB : receiveB;
   current.vfoLetter = useB ? 'B' : 'A';
   current.frequencyMHz = useB ? frequencyB : frequencyA;
   current.haveFrequency = useB ? haveB : haveA;
}

const char* K4Protocol::startupCommands() {
   return "K41;AI4;SIFP1;SIRF1;SMH1;TM1;FA;FB;FT;MD;DT;IF;TQ;SMH;SM;";
}

const char* K4Protocol::pollCommands() {
   return "TQ;SMH;SM;";
}

const char* K4Protocol::keepaliveCommand() {
   return "PING;";
}

void K4Protocol::setMode(char code) {
   modeCode = code;
   const char* name = "";
   switch (code) {
      case '1': name = "LSB"; break;
      case '2': name = "USB"; break;
      case '3': name = "CW"; break;
      case '4': name = "FM"; break;
      case '5': name = "AM"; break;
      case '6':
         switch (dataMode) {
            case '1': name = "AFSK"; break;
            case '2': name = "FSK"; break;
            case '3': name = "PSK"; break;
            default: name = "DATA"; break;
         }
         break;
      case '7': name = "CW REV"; break;
      case '9': name = "DATA REV"; break;
      default: return;
   }
   snprintf(current.mode, sizeof(current.mode), "%s", name);
}

bool K4Protocol::accept(const char* response) {
   if (!response) {
      return false;
   }
   const size_t length = strlen(response);
   if (length < 2 || length > 128) {
      return false;
   }
   const size_t bodyLength = response[length - 1] == ';' ? length - 1 : length;
   if (bodyLength < 2) {
      return false;
   }

   if (bodyLength >= 4 && strncmp(response, "SIFP", 4) == 0) {
      return readFloatField(response + 4, bodyLength - 4, "VS", current.supplyV);
   }
   if (bodyLength >= 4 && strncmp(response, "SIRF", 4) == 0) {
      const bool havePa = readFloatField(response + 4, bodyLength - 4, "PT", current.paTempC);
      const bool haveLpa = readFloatField(response + 4, bodyLength - 4, "LT", current.lpaTempC);
      return havePa || haveLpa;
   }

   if (bodyLength == 7 && strncmp(response, "SMH", 3) == 0) {
      const char* value = response + 3;
      if ((value[0] != '+' && value[0] != '-') || !digits(value + 1, 3)) {
         return false;
      }
      // +000 while SM reports zero bars is not a
      // usable dBm reading in that case; retain the verified zero-bar state.
      if (strncmp(value, "+000", 4) == 0) {
         current.haveSignal = signalBars == 0;
         current.signalDbm = current.haveSignal ? -127.0f : NAN;
         current.signalZeroBars = current.haveSignal;
      } else {
         current.signalDbm = strtof(value, nullptr);
         current.haveSignal = true;
         current.signalZeroBars = false;
      }
      return true;
   }
   if (bodyLength >= 4 && bodyLength <= 6 && strncmp(response, "SM", 2) == 0 &&
       digits(response + 2, bodyLength - 2)) {
      const int bars = atoi(response + 2);
      if (bars > 42) {
         return false;
      }
      signalBars = bars;
      if (bars == 0) {
         current.signalDbm = -127.0f;
         current.haveSignal = true;
         current.signalZeroBars = true;
      } else if (current.signalDbm == -127.0f) {
         current.signalDbm = NAN;
         current.haveSignal = false;
         current.signalZeroBars = false;
      }
      return true;
   }
   if (bodyLength == 14 && strncmp(response, "TM", 2) == 0 && digits(response + 2, 12)) {
      // TM: ALC bars, compression dB, forward watts, SWR in tenths.
      char field[4] = {};
      memcpy(field, response + 2, 3);
      current.alcBars = static_cast<float>(atoi(field));
      memcpy(field, response + 5, 3);
      current.compressionDb = static_cast<float>(atoi(field));
      memcpy(field, response + 8, 3);
      current.forwardWatts = static_cast<float>(atoi(field));
      memcpy(field, response + 11, 3);
      current.swr = static_cast<float>(atoi(field)) / 10.0f;
      current.haveTxMeters = true;
      return true;
   }
   if (bodyLength == 13 && (strncmp(response, "FA", 2) == 0 || strncmp(response, "FB", 2) == 0) &&
       digits(response + 2, 11)) {
      const double frequency = strtod(response + 2, nullptr) / 1e6;
      if (response[1] == 'A') {
         frequencyA = frequency;
         haveA = true;
      } else {
         frequencyB = frequency;
         haveB = true;
      }
      selectFrequency();
      return true;
   }
   if (bodyLength >= 35 && strncmp(response, "IF", 2) == 0 && digits(response + 2, 11)) {
      // TR4W's uElecraftIF.pas documents the consumed 33-byte IF payload.
      const char* payload = response + 2;
      if (!digits(payload + 17, 4) || !digits(payload + 24, 2)) {
         return false;
      }
      receiveB = payload[28] == '1';
      if (receiveB) {
         if (!haveB) {
            frequencyB = strtod(payload, nullptr) / 1e6;
            haveB = true;
         }
      } else {
         if (!haveA) {
            frequencyA = strtod(payload, nullptr) / 1e6;
            haveA = true;
         }
      }
      current.transmitting = payload[26] == '1';
      split = payload[30] == '1';
      if (payload[32] >= '0' && payload[32] <= '3') {
         dataMode = payload[32];
      }
      setMode(payload[27]);
      selectFrequency();
      return true;
   }
   if (bodyLength == 3 && strncmp(response, "FT", 2) == 0 &&
       (response[2] == '0' || response[2] == '1')) {
      split = response[2] == '1';
      selectFrequency();
      return true;
   }
   if (bodyLength == 3 && strncmp(response, "MD", 2) == 0) {
      setMode(response[2]);
      return true;
   }
   if (bodyLength == 3 && strncmp(response, "DT", 2) == 0 && response[2] >= '0' && response[2] <= '3') {
      dataMode = response[2];
      if (modeCode == '6') {
         setMode(modeCode);
      }
      return true;
   }
   if (bodyLength == 3 && strncmp(response, "TQ", 2) == 0 && (response[2] == '0' || response[2] == '1')) {
      current.transmitting = response[2] == '1';
      selectFrequency();
      return true;
   }
   return false;
}

bool K4Protocol::parseDiscovery(const char* response, const char* senderIp,
                                K4DiscoveryReply& result) {
   result = {};
   if (!response || strlen(response) > 255) {
      return false;
   }
   char copy[256];
   snprintf(copy, sizeof(copy), "%s", response);
   char* fields[4] = {copy};
   int separators = 0;
   for (char* cursor = copy; *cursor; cursor++) {
      if (*cursor == ':') {
         if (separators == 3) {
            return false;
         }
         *cursor = 0;
         fields[++separators] = cursor + 1;
      }
   }
   if (separators != 3 || (strcmp(fields[0], "k4") != 0 && strcmp(fields[0], "k4z") != 0)) {
      return false;
   }
   if (!*fields[3] || strlen(fields[3]) >= sizeof(result.serial)) {
      return false;
   }
   result.rigType[0] = 'k';
   result.rigType[1] = '4';
   if (fields[0][2] == 'z') {
      result.rigType[2] = 'z';
   }
   snprintf(result.serial, sizeof(result.serial), "%s", fields[3]);
   for (char* cursor = fields[2]; *cursor;) {
      while (*cursor == ' ' || *cursor == ',' || *cursor == ';') {
         cursor++;
      }
      if (!*cursor) {
         break;
      }
      char* start = cursor;
      while (*cursor && *cursor != ' ' && *cursor != ',' && *cursor != ';') {
         cursor++;
      }
      const char ending = *cursor;
      *cursor = 0;
      if (!ipv4(start) || result.addressCount == 4) {
         return false;
      }
      snprintf(result.addresses[result.addressCount], sizeof(result.addresses[0]), "%s", start);
      result.addressCount++;
      if (!ending) {
         break;
      }
      cursor++;
   }
   if (result.addressCount == 0) {
      return false;
   }
   for (uint8_t index = 1; index < result.addressCount; index++) {
      if (sameAddress(result.addresses[index], senderIp)) {
         char first[16];
         memcpy(first, result.addresses[0], sizeof(first));
         memcpy(result.addresses[0], result.addresses[index], sizeof(first));
         memcpy(result.addresses[index], first, sizeof(first));
         break;
      }
   }
   return true;
}
