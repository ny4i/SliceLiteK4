#include "Vfo.h"
#include "K4.h"

#include <math.h>

void vfoBegin() {}
bool vfoActive() { return false; }
void vfoExit(const char*) {}
bool vfoKnob(int32_t) { return false; }
bool vfoTouch(const TouchEvent&, bool) { return false; }
bool vfoLoop() { return false; }
long long vfoShownHz() { return llround(k4.freqMHz * 1e6); }
uint32_t vfoStepHz() { return 100; }
int vfoButtonCount() { return 0; }
const VfoButton& vfoButton(int) {
   static const VfoButton unused = {};
   return unused;
}
void vfoButtonRect(int, int& x, int& y, int& w, int& h) {
   x = y = w = h = 0;
}
