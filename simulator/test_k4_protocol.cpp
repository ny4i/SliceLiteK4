#include "../SliceOled/K4Protocol.h"

#include <cassert>
#include <cmath>
#include <cstring>
#include <string>

int main() {
   K4Protocol protocol;
   assert(protocol.accept("FA00014074000;"));
   assert(std::fabs(protocol.reading().frequencyMHz - 14.074) < 0.000001);
   assert(protocol.accept("MD2;"));
   assert(std::strcmp(protocol.reading().mode, "USB") == 0);
   assert(protocol.accept("MD6;"));
   assert(protocol.accept("DT1;"));
   assert(std::strcmp(protocol.reading().mode, "AFSK") == 0);
   assert(protocol.accept("SMH$-073;"));
   assert(protocol.reading().signalDbm == -73);
   assert(!protocol.accept("SMH$-ABC;"));
   K4Protocol meter;
   assert(meter.accept("SMH$+000;"));
   assert(!meter.reading().haveSignal);
   assert(meter.accept("SM$00;"));
   assert(meter.reading().haveSignal && meter.reading().signalDbm == -127);
   assert(meter.reading().signalZeroBars);
   assert(meter.accept("SMH$+000;"));
   assert(meter.reading().signalDbm == -127);
   assert(meter.accept("SM$07;"));
   assert(!meter.reading().haveSignal);
   assert(!meter.reading().signalZeroBars);
   assert(meter.accept("SMH$-090;"));
   assert(meter.reading().haveSignal && meter.reading().signalDbm == -90);
   assert(!meter.accept("SM$43;"));
   assert(protocol.accept("TM007012085014;"));
   assert(protocol.reading().alcBars == 7);
   assert(protocol.reading().compressionDb == 12);
   assert(protocol.reading().forwardWatts == 85);
   assert(std::fabs(protocol.reading().swr - 1.4) < 0.001);
   assert(protocol.accept("TQ1;"));
   assert(protocol.reading().transmitting);
   assert(protocol.accept("TQ0;"));
   assert(!protocol.reading().transmitting);
   assert(protocol.accept("FB00014075000;"));
   assert(protocol.accept("FT1;"));
   assert(protocol.accept("TQ1;"));
   assert(protocol.reading().vfoLetter == 'B');
   assert(std::fabs(protocol.reading().frequencyMHz - 14.075) < 0.000001);
   const std::string txIf = std::string("IF") + "00014074000" + "     " + "+0000" +
                            "00" + " " + "00" + "1" + "2" + "0" + "0" + "1" + "0" + "0" + "1 ";
   assert(protocol.accept(txIf.c_str()));
   assert(protocol.reading().vfoLetter == 'B');
   assert(std::fabs(protocol.reading().frequencyMHz - 14.075) < 0.000001);
   assert(protocol.accept("TQ0;"));
   assert(protocol.reading().vfoLetter == 'A');
   assert(!protocol.accept("TX;"));  // TX is a set command, not a radio status response.

   K4Protocol captured;
   assert(captured.accept("IF00007023940     +000000 0003000001 ;"));
   assert(captured.accept("FA00007023940;"));
   assert(captured.accept("FB00007027470;"));
   assert(captured.accept("FT0;"));
   assert(std::fabs(captured.reading().frequencyMHz - 7.02394) < 0.000001);
   assert(std::strcmp(captured.reading().mode, "CW") == 0);

   K4DiscoveryReply reply = {};
   assert(K4Protocol::parseDiscovery("k4z:0:192.168.73.159 192.168.73.110:199",
                                      "192.168.73.110", reply));
   assert(reply.addressCount == 2);
   assert(std::strcmp(reply.addresses[0], "192.168.73.110") == 0);
   assert(std::strcmp(reply.serial, "199") == 0);
   assert(K4Protocol::parseDiscovery("k4:NY4I:192.168.73.108:278",
                                      "192.168.73.108", reply));
   assert(std::strcmp(reply.rigType, "k4") == 0);
   assert(!K4Protocol::parseDiscovery("k4:0:1.2.3.4:5:6", "1.2.3.4", reply));
   assert(!K4Protocol::parseDiscovery("k4:0::278", "", reply));
}
