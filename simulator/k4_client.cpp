#include "../SliceOled/K4Protocol.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using Socket = SOCKET;
using AddressLength = int;
static const Socket INVALID = INVALID_SOCKET;
static void closeSocket(Socket socket) { closesocket(socket); }
#else
#include <arpa/inet.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using Socket = int;
using AddressLength = socklen_t;
static const Socket INVALID = -1;
static void closeSocket(Socket socket) { close(socket); }
#endif

static double secondsSince(const std::chrono::steady_clock::time_point& start) {
   return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

static void publish(const char* state, const K4Reading& reading) {
   std::printf("{\"state\":\"%s\",\"frequencyMHz\":%.6f,\"vfo\":\"%c\",\"mode\":\"%s\","
               "\"signalDbm\":%.1f,\"signalZeroBars\":%s,\"forwardWatts\":%.1f,\"swr\":%.2f,"
               "\"alcBars\":%.1f,\"compressionDb\":%.1f,\"supplyV\":%.2f,"
               "\"paTempC\":%.1f,\"lpaTempC\":%.1f}\n",
               state, reading.frequencyMHz, reading.vfoLetter, reading.mode,
               reading.haveSignal ? reading.signalDbm : -999.0f,
               reading.signalZeroBars ? "true" : "false",
               reading.haveTxMeters ? reading.forwardWatts : -1.0f,
               reading.haveTxMeters ? reading.swr : -1.0f,
               reading.haveTxMeters ? reading.alcBars : -1.0f,
               reading.haveTxMeters ? reading.compressionDb : -1.0f,
               std::isfinite(reading.supplyV) ? reading.supplyV : -999.0f,
               std::isfinite(reading.paTempC) ? reading.paTempC : -999.0f,
               std::isfinite(reading.lpaTempC) ? reading.lpaTempC : -999.0f);
   std::fflush(stdout);
}

static Socket connectRadio(const char* ip) {
   sockaddr_in address = {};
   address.sin_family = AF_INET;
   address.sin_port = htons(9200);
   if (inet_pton(AF_INET, ip, &address.sin_addr) != 1) {
      return INVALID;
   }
   Socket socket = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
   if (socket == INVALID) {
      return INVALID;
   }
   if (connect(socket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
      closeSocket(socket);
      return INVALID;
   }
   return socket;
}

static bool sendCommands(Socket socket, const char* commands) {
   size_t remaining = std::strlen(commands);
   while (remaining > 0) {
      int sent = send(socket, commands, static_cast<int>(remaining), 0);
      if (sent <= 0) {
         return false;
      }
      commands += sent;
      remaining -= static_cast<size_t>(sent);
   }
   return true;
}

static int discover(const char* localIp) {
   sockaddr_in local = {};
   local.sin_family = AF_INET;
   if (inet_pton(AF_INET, localIp, &local.sin_addr) != 1) {
      return 2;
   }
   Socket socket = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
   if (socket == INVALID) {
      return 1;
   }
   int enabled = 1;
   if (setsockopt(socket, SOL_SOCKET, SO_BROADCAST,
                  reinterpret_cast<const char*>(&enabled), sizeof(enabled)) != 0 ||
       bind(socket, reinterpret_cast<sockaddr*>(&local), sizeof(local)) != 0) {
      closeSocket(socket);
      return 1;
   }
   sockaddr_in target = {};
   target.sin_family = AF_INET;
   target.sin_port = htons(9100);
   inet_pton(AF_INET, "255.255.255.255", &target.sin_addr);
   sendto(socket, "findk4", 6, 0, reinterpret_cast<sockaddr*>(&target), sizeof(target));
   auto started = std::chrono::steady_clock::now();
   while (secondsSince(started) < 1.5) {
      fd_set readable;
      FD_ZERO(&readable);
      FD_SET(socket, &readable);
      timeval timeout = {0, 200000};
      if (select(static_cast<int>(socket + 1), &readable, nullptr, nullptr, &timeout) <= 0) {
         continue;
      }
      sockaddr_in sender = {};
      AddressLength senderLength = sizeof(sender);
      char response[256];
      int count = recvfrom(socket, response, sizeof(response) - 1, 0,
                           reinterpret_cast<sockaddr*>(&sender), &senderLength);
      if (count <= 0) {
         continue;
      }
      response[count] = 0;
      char senderIp[16] = {};
      inet_ntop(AF_INET, &sender.sin_addr, senderIp, sizeof(senderIp));
      K4DiscoveryReply found;
      if (K4Protocol::parseDiscovery(response, senderIp, found)) {
         std::printf("{\"ip\":\"%s\",\"model\":\"%s\"}\n", found.addresses[0],
                     std::strcmp(found.rigType, "k4z") == 0 ? "K4 Zero" : "K4");
         std::fflush(stdout);
      }
   }
   closeSocket(socket);
   return 0;
}

int main(int argc, char** argv) {
   if (argc != 2 && argc != 3) {
      std::fprintf(stderr, "Usage: k4_client <radio-ip> | --discover <local-ip>\n");
      return 2;
   }
#ifdef _WIN32
   WSADATA winsock = {};
   if (WSAStartup(MAKEWORD(2, 2), &winsock) != 0) {
      return 1;
   }
#endif
   if (argc == 3) {
      return std::strcmp(argv[1], "--discover") == 0 ? discover(argv[2]) : 2;
   }
   K4Protocol protocol;
   for (;;) {
      publish("off", protocol.reading());
      Socket socket = connectRadio(argv[1]);
      if (socket == INVALID) {
         std::this_thread::sleep_for(std::chrono::seconds(3));
         continue;
      }
      protocol.reset();
      // SIFP1 and SIRF1 enable supply and temperature reports for this client.
      const char* initial = K4Protocol::startupCommands();
      if (!sendCommands(socket, initial)) {
         closeSocket(socket);
         continue;
      }
      auto lastPoll = std::chrono::steady_clock::now();
      auto lastPublish = lastPoll;
      auto lastPing = lastPoll;
      char command[129] = {};
      size_t used = 0;
      bool connected = true;
      publish("starting", protocol.reading());
      while (connected) {
         fd_set readable;
         FD_ZERO(&readable);
         FD_SET(socket, &readable);
         timeval timeout = {0, 100000};
         int ready = select(static_cast<int>(socket + 1), &readable, nullptr, nullptr, &timeout);
         if (ready < 0) {
            break;
         }
         if (ready > 0) {
            char incoming[256];
            int count = recv(socket, incoming, sizeof(incoming), 0);
            if (count <= 0) {
               break;
            }
            for (int index = 0; index < count; index++) {
               const char ch = incoming[index];
               if (ch == ';') {
                  command[used] = 0;
                  protocol.accept(command);
                  used = 0;
               } else if (used < sizeof(command) - 1 && ch >= 32 && ch <= 126) {
                  command[used++] = ch;
               } else {
                  used = 0;
               }
            }
         }
         if (secondsSince(lastPoll) >= 0.5) {
            const char* poll = K4Protocol::pollCommands();
            connected = sendCommands(socket, poll);
            lastPoll = std::chrono::steady_clock::now();
         }
         if (secondsSince(lastPing) >= 1.0) {
            const char* ping = K4Protocol::keepaliveCommand();
            connected = connected && sendCommands(socket, ping);
            lastPing = std::chrono::steady_clock::now();
         }
         if (secondsSince(lastPublish) >= 0.15) {
            const K4Reading& reading = protocol.reading();
            publish(reading.haveFrequency ? (reading.transmitting ? "tx" : "rx") : "starting", reading);
            lastPublish = std::chrono::steady_clock::now();
         }
      }
      closeSocket(socket);
      std::this_thread::sleep_for(std::chrono::seconds(1));
   }
}
