// FlexRadio SmartSDR API client (non-GUI).
//
// - Pings the radio to tell "powered off" from "on but idle".
// - Connects to TCP 4992 as a non-GUI client (does not use a SmartSDR slot).
//   Read-only unless knob tuning is turned on (setup page, and
//   ENABLE_RADIO_CONTROL in the build); then only "slice tune" and
//   "slice set <n> active=1" can be sent (see sendControl()).
// - Follows slice, client, interlock (TX) and meter status messages.
// - Receives meter values as VITA-49 UDP packets on FLEX_METER_PORT.
// - Listens for radio discovery broadcasts (UDP 4992) to build a pick list.

#include "Flex.h"
#include "config.h"
#include "Setup.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <math.h>
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"

FlexInfo flex;

static char radioIp[16] = "";
static IPAddress radioAddr;           // radioIp parsed, for checking where meter packets come from
static WiFiClient tcp;
static WiFiUDP mudp, dudp;
static bool autoPicked = false;     // radio chosen automatically (single discovered radio)

static FlexFound found[FLEX_MAX_FOUND];
static bool begun = false, tcpUp = false, connectFailed = false;
static uint32_t beginMs = 0, lastConnectTry = 0, lastRxMs = 0, lastKeepalive = 0;
static uint32_t ourHandle = 0;
static uint16_t seq = 1, infoSeq = 0;

// ---- ping ----
static esp_ping_handle_t pingHdl = nullptr;
static volatile uint32_t lastPingOkMs = 0;
static volatile bool everPinged = false;

static void onPingOk(esp_ping_handle_t, void*) { lastPingOkMs = millis(); everPinged = true; }

static void startPing() {
  if (pingHdl) return;
  ip_addr_t target;
  if (!radioIp[0] || !ipaddr_aton(radioIp, &target)) return;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  cfg.target_addr = target;
  cfg.count = ESP_PING_COUNT_INFINITE;
  cfg.interval_ms = 2000;
  cfg.timeout_ms = 1500;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = onPingOk;
  esp_err_t e = esp_ping_new_session(&cfg, &cbs, &pingHdl);
  if (e == ESP_OK) e = esp_ping_start(pingHdl);
  else pingHdl = nullptr;
  Serial.printf("Flex: ping session to %s: %s\n", radioIp, esp_err_to_name(e));
}

static void stopPing() {
  if (pingHdl) {
    esp_ping_stop(pingHdl);
    esp_ping_delete_session(pingHdl);
    pingHdl = nullptr;
  }
  everPinged = false;
  lastPingOkMs = 0;
}

static bool pingRecentlyOk() {
  return everPinged && (millis() - lastPingOkMs) < 7000;
}

// ---- radio model ----
struct Slice {
  bool inUse = false, active = false, tx = false, locked = false;
  char letter = 'A';
  char mode[8] = "";
  double freq = 0;
  uint32_t owner = 0;            // client_handle of the SmartSDR that owns the slice
};
static const int MAX_SLICES = 8;
static Slice slices[MAX_SLICES];
static float levelDbm[MAX_SLICES];

static const int MAX_CLIENTS = 8;
static uint32_t clients[MAX_CLIENTS];
static char clientStation[MAX_CLIENTS][24];
static bool clientGui[MAX_CLIENTS];      // a SmartSDR-type (GUI) client, not CAT / DAX / utilities

static bool transmitting = false;
static float compLo = NAN, compHi = NAN;   // COMPPEAK range over one transmission (logged)

enum MeterKind : uint8_t { M_OTHER = 0, M_LEVEL, M_FWD, M_SWR, M_MIC, M_MICPEAK, M_COMP,
                           M_VPA, M_VCPU, M_PAAMPS, M_PATEMP, M_FET1, M_FET2, M_FAN, M_PASTAT };
struct MeterDef {
  uint16_t id = 0;
  uint8_t kind = M_OTHER;
  int8_t slice = -1;
  char src[8] = "";
  char nam[12] = "";
  int num = -1;
};
static const int MAX_METERS = 96;
static MeterDef meters[MAX_METERS];
static int meterCount = 0;
static float fetC[2] = {NAN, NAN};

static void resetModel() {
  for (auto& s : slices) s = Slice();
  for (auto& l : levelDbm) l = NAN;
  for (int i = 0; i < MAX_CLIENTS; i++) { clients[i] = 0; clientStation[i][0] = 0; clientGui[i] = false; }
  meterCount = 0;
  transmitting = false;
  flex.haveSlice = false;
  flex.sDbm = flex.fwdW = flex.swr = flex.micDb = flex.micPeakDb = flex.compDb = NAN;
  flex.supplyV = flex.supplyCpuV = flex.paAmps = flex.paTempC = flex.fetTempC = flex.fanRpm = NAN;
  flex.paStatus = -1;
  fetC[0] = fetC[1] = NAN;
  flex.station[0] = 0;
}

// ---- small parsing helpers ----
// Find "key=value" in a space-separated status line. Returns false if absent.
static bool kv(const char* line, const char* key, char* out, size_t n) {
  size_t kl = strlen(key);
  const char* p = line;
  while ((p = strstr(p, key)) != nullptr) {
    bool startOk = (p == line) || p[-1] == ' ' || p[-1] == '|' || p[-1] == ',';
    if (startOk && p[kl] == '=') {
      p += kl + 1;
      bool quoted = (*p == '"');
      if (quoted) p++;
      size_t i = 0;
      while (*p && i + 1 < n && (quoted ? *p != '"' : (*p != ' ' && *p != ','))) out[i++] = *p++;
      out[i] = 0;
      return true;
    }
    p += kl;
  }
  return false;
}

static void send(const char* cmd) {
  if (!tcpUp) return;
  tcp.printf("C%u|%s\n", seq, cmd);
  seq++;
}

// ---- commands that change the radio ----
// Every command that changes something goes through sendControl(), which only
// lets through the few commands SliceOled is allowed to send, and nothing at
// all unless knob tuning is on (ENABLE_RADIO_CONTROL in the build and the
// switch on the setup page). Their replies are matched up so a
// refusal can be logged and shown.
struct Pending { uint16_t seq; uint32_t ms; char cmd[40]; };
static Pending pending[8];
static char ctlErr[32] = "";
static uint32_t ctlErrMs = 0;

#if ENABLE_RADIO_CONTROL
static bool allowedControl(const char* cmd) {
  int n;
  char tail[16];
  if (sscanf(cmd, "slice tune %d %15s", &n, tail) == 2) return true;
  if (sscanf(cmd, "slice set %d %15s", &n, tail) == 2 && !strcmp(tail, "active=1")) return true;
  return false;
}
#endif

static bool sendControl(const char* cmd) {
#if ENABLE_RADIO_CONTROL
  if (!setupRadioControl() || !tcpUp || transmitting || !allowedControl(cmd)) return false;
  Pending* slot = &pending[0];                    // reuse the oldest entry
  for (auto& p : pending) if (p.ms < slot->ms) slot = &p;
  slot->seq = seq; slot->ms = millis(); if (!slot->ms) slot->ms = 1;
  strlcpy(slot->cmd, cmd, sizeof(slot->cmd));
  Serial.printf("Flex: > %s\n", cmd);
  send(cmd);
  return true;
#else
  (void)cmd;
  return false;
#endif
}

static const char* errText(uint32_t e) {
  switch (e) {
    case 0x50000068: return "Slice is locked";
    case 0x5000000C: return "Out of range";
    case 0x5000000D: return "No such slice";
    case 0x5000001D: return "Radio is busy";
    default:         return nullptr;
  }
}

static void handleControlReply(uint16_t s, uint32_t err) {
  for (auto& p : pending) {
    if (!p.ms || p.seq != s) continue;
    if (err) {
      Serial.printf("Flex: '%s' refused, error 0x%08lX\n", p.cmd, (unsigned long)err);
      const char* t = errText(err);
      if (t) strlcpy(ctlErr, t, sizeof(ctlErr));
      else snprintf(ctlErr, sizeof(ctlErr), "Radio error %08lX", (unsigned long)err);
      ctlErrMs = millis();
    } else {
      // The radio doesn't send the client that tuned a slice its new
      // frequency, so record it here once the radio has accepted it.
      int n;
      double mhz;
      if (sscanf(p.cmd, "slice tune %d %lf", &n, &mhz) == 2 && n >= 0 && n < MAX_SLICES && slices[n].inUse)
        slices[n].freq = mhz;
    }
    p.ms = 0;
    return;
  }
}

// ---- status handlers ----
static void handleSlice(const char* msg) {         // "slice 0 in_use=1 RF_frequency=14.2 ..."
  int idx = atoi(msg + 6);
  if (idx < 0 || idx >= MAX_SLICES) return;
  Slice& s = slices[idx];
  char v[32];
  if (kv(msg, "in_use", v, sizeof(v))) {
    s.inUse = atoi(v) != 0;
    if (!s.inUse) { s = Slice(); levelDbm[idx] = NAN; return; }
  }
  if (kv(msg, "RF_frequency", v, sizeof(v))) s.freq = atof(v);
  if (kv(msg, "mode", v, sizeof(v))) strlcpy(s.mode, v, sizeof(s.mode));
  if (kv(msg, "active", v, sizeof(v))) s.active = atoi(v) != 0;
  if (kv(msg, "tx", v, sizeof(v))) s.tx = atoi(v) != 0;
  if (kv(msg, "lock", v, sizeof(v))) s.locked = atoi(v) != 0;
  if (kv(msg, "client_handle", v, sizeof(v))) s.owner = strtoul(v, nullptr, 16);
  if (kv(msg, "index_letter", v, sizeof(v)) && v[0]) s.letter = v[0];
  else if (s.letter == 'A' && idx > 0) s.letter = 'A' + idx;
}

static void handleClient(const char* msg) {        // "client 0x1234ABCD connected ..." / "... disconnected"
  uint32_t h = strtoul(msg + 7, nullptr, 16);
  if (h == 0 || h == ourHandle) return;
  bool gone = strstr(msg, " disconnected") != nullptr;
  bool conn = strstr(msg, " connected") != nullptr;
  int slot = -1, freeSlot = -1;
  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (clients[i] == h) slot = i;
    if (clients[i] == 0 && freeSlot < 0) freeSlot = i;
  }
  if (gone) {
    if (slot >= 0) { clients[slot] = 0; clientStation[slot][0] = 0; clientGui[slot] = false; }
    return;
  }
  if (!conn && slot < 0) return;
  if (slot < 0) slot = freeSlot;
  if (slot < 0) return;
  clients[slot] = h;
  char v[40];
  // Only SmartSDR-type (GUI) clients carry a client_id; CAT, DAX, loggers and
  // other displays like this one do not, so they don't count as an operator.
  if (kv(msg, "client_id", v, sizeof(v)) && v[0]) clientGui[slot] = true;
  if (kv(msg, "station", v, sizeof(v)) && v[0]) strlcpy(clientStation[slot], v, sizeof(clientStation[slot]));
}

static void handleInterlock(const char* msg) {
  char v[24];
  if (!kv(msg, "state", v, sizeof(v))) return;
  // Switch as soon as PTT is requested rather than waiting for the radio to
  // finish its TX sequencing; stay in TX until it is back in receive.
  bool was = transmitting;
  transmitting = !strcmp(v, "PTT_REQUESTED") || !strcmp(v, "TRANSMITTING") || !strcmp(v, "UNKEY_REQUESTED");
  if (transmitting && !was) compLo = compHi = NAN;
  if (!transmitting && was && !isnan(compLo))
    Serial.printf("Flex: TX COMPPEAK %.1f .. %.1f dB\n", compLo, compHi);
  static char lastState[24] = "";
  if (strcmp(v, lastState)) {
    Serial.printf("Flex: %lu ms interlock %s\n",(unsigned long)millis(), v);
    strlcpy(lastState, v, sizeof(lastState));
  }
}

static MeterDef* meterById(uint16_t id, bool create) {
  for (int i = 0; i < meterCount; i++) if (meters[i].id == id) return &meters[i];
  if (!create || meterCount >= MAX_METERS) return nullptr;
  meters[meterCount] = MeterDef();
  meters[meterCount].id = id;
  return &meters[meterCount++];
}

static void classify(MeterDef& m) {
  m.kind = M_OTHER; m.slice = -1;
  if (strcmp(m.src, "SLC") == 0 && strcmp(m.nam, "LEVEL") == 0 && m.num >= 0 && m.num < MAX_SLICES) {
    m.kind = M_LEVEL; m.slice = m.num;
  } else if (strncmp(m.src, "TX", 2) == 0 && strcmp(m.nam, "FWDPWR") == 0) m.kind = M_FWD;
  else if (strncmp(m.src, "TX", 2) == 0 && strcmp(m.nam, "SWR") == 0) m.kind = M_SWR;
  else if (strncmp(m.src, "COD", 3) == 0 && strcmp(m.nam, "MIC") == 0) m.kind = M_MIC;
  else if (strncmp(m.src, "COD", 3) == 0 && strcmp(m.nam, "MICPEAK") == 0) m.kind = M_MICPEAK;
  else if (strncmp(m.src, "TX", 2) == 0 && strcmp(m.nam, "COMPPEAK") == 0) m.kind = M_COMP;
  else if (strncmp(m.src, "TX", 2) == 0 && strcmp(m.nam, "PATEMP") == 0) m.kind = M_PATEMP;
  else if (strncmp(m.src, "RAD", 3) == 0) {
    if (!strcmp(m.nam, "+13.8A")) m.kind = M_VPA;
    else if (!strcmp(m.nam, "+13.8B")) m.kind = M_VCPU;
    else if (!strcmp(m.nam, "PACURRENT")) m.kind = M_PAAMPS;
    else if (!strcmp(m.nam, "PAFETQ1TEMP")) m.kind = M_FET1;
    else if (!strcmp(m.nam, "PAFETQ2TEMP")) m.kind = M_FET2;
    else if (!strcmp(m.nam, "MAINFAN")) m.kind = M_FAN;
    else if (!strcmp(m.nam, "PASTAT")) m.kind = M_PASTAT;
  }
}

// "meter 12.src=TX-#12.num=1#12.nam=FWDPWR#..."  or  "meter 12 removed"
static void handleMeter(const char* msg) {
  const char* p = msg + 6;
  if (strstr(p, "removed")) {
    uint16_t id = atoi(p);
    for (int i = 0; i < meterCount; i++) if (meters[i].id == id) { meters[i] = meters[--meterCount]; break; }
    return;
  }
  while (*p) {
    const char* end = strchr(p, '#');
    size_t len = end ? (size_t)(end - p) : strlen(p);
    char tok[64];
    if (len < sizeof(tok)) {
      memcpy(tok, p, len); tok[len] = 0;
      char* dot = strchr(tok, '.');
      char* eq = dot ? strchr(dot, '=') : nullptr;
      if (dot && eq) {
        *dot = 0; *eq = 0;
        uint16_t id = atoi(tok);
        const char* key = dot + 1; const char* val = eq + 1;
        MeterDef* m = meterById(id, true);
        if (m) {
          if (!strcmp(key, "src")) strlcpy(m->src, val, sizeof(m->src));
          else if (!strcmp(key, "nam")) strlcpy(m->nam, val, sizeof(m->nam));
          else if (!strcmp(key, "num")) m->num = (int)strtol(val, nullptr, 0);
        }
      }
    }
    if (!end) break;
    p = end + 1;
  }
  // Classify, then forget fully described meters we don't display, so the
  // table only holds the few we need however many meters the radio has.
  for (int i = 0; i < meterCount; ) {
    MeterDef& m = meters[i];
    uint8_t was = m.kind;
    classify(m);
    if (m.kind != M_OTHER && m.kind != was)
      Serial.printf("Flex: meter %u = %s-%d %s\n", m.id, m.src, m.num, m.nam);
    if (m.kind == M_OTHER && m.src[0] && m.nam[0] && m.num >= 0) meters[i] = meters[--meterCount];
    else i++;
  }
}

// ---- TX power meter full scale ----
// The third group of the radio's serial number holds the model: 051x / 052x is a
// 500 W Aurora (full scale 600 W); everything else is a 100 W radio (120 W).
static char radioSerial[24] = "";

static bool serialIsAurora(const char* serial, bool& known) {
  known = false;
  const char* p = serial;
  for (int dashes = 0; dashes < 2; p++) {          // skip to the third group
    if (!*p) return false;
    if (*p == '-') dashes++;
  }
  if (strlen(p) < 3) return false;
  known = true;
  return !strncmp(p, "051", 3) || !strncmp(p, "052", 3);
}

static void updateFullScale() {
  if (FLEX_POWER_FULL_SCALE_W > 0) { flex.powerFullScaleW = FLEX_POWER_FULL_SCALE_W; return; }
  bool known;
  bool aurora = serialIsAurora(radioSerial, known);
  if (!known) aurora = strncmp(flex.model, "AU-", 3) == 0;   // no serial yet: go by the model name
  flex.powerFullScaleW = aurora ? 600 : 120;
}

static void handleInfo(const char* body) {       // model="AU-520",...,name="F4-520",...
  char v[24];
  if (kv(body, "model", v, sizeof(v))) strlcpy(flex.model, v, sizeof(flex.model));
  if (kv(body, "name", v, sizeof(v)) && !flex.nickname[0]) strlcpy(flex.nickname, v, sizeof(flex.nickname));
  if ((kv(body, "chassis_serial", v, sizeof(v)) || kv(body, "serial", v, sizeof(v))) && v[0])
    strlcpy(radioSerial, v, sizeof(radioSerial));
  updateFullScale();
  Serial.printf("Flex: %s serial %s, power scale %.0f W\n", flex.model, radioSerial[0] ? radioSerial : "?", flex.powerFullScaleW);
}

static void handleLine(char* line) {
  lastRxMs = millis();
  switch (line[0]) {
    case 'H':
      ourHandle = strtoul(line + 1, nullptr, 16);
      return;
    case 'R': {                                   // R<seq>|<err>|<body>
      uint16_t s = atoi(line + 1);
      char* bar = strchr(line, '|');
      char* body = bar ? strchr(bar + 1, '|') : nullptr;
      if (s == infoSeq && body) handleInfo(body + 1);
      if (bar) handleControlReply(s, strtoul(bar + 1, nullptr, 16));
      return;
    }
    case 'S': {
      char* msg = strchr(line, '|');
      if (!msg) return;
      msg++;
      if (!strncmp(msg, "slice ", 6)) handleSlice(msg);
      else if (!strncmp(msg, "meter ", 6)) handleMeter(msg);
      else if (!strncmp(msg, "client ", 7)) handleClient(msg);
      else if (!strncmp(msg, "interlock ", 10)) handleInterlock(msg);
      else if (!strncmp(msg, "radio ", 6)) {
        char v[24];
        if (kv(msg, "nickname", v, sizeof(v))) strlcpy(flex.nickname, v, sizeof(flex.nickname));
      }
      return;
    }
    default:
      return;
  }
}

// Length of the "S<handle>|meter " prefix if line[0..n) is a meter status line, else 0.
static size_t meterPrefixLen(const char* l, size_t n) {
  if (n < 2 || l[0] != 'S') return 0;
  const char* bar = (const char*)memchr(l, '|', n);
  if (!bar) return 0;
  size_t pre = (size_t)(bar - l) + 7;
  if (pre > n || strncmp(bar + 1, "meter ", 6)) return 0;
  return pre;
}

// ---- VITA-49 meter packets ----
uint32_t flexPktCount = 0, flexPktBad = 0;   // meter UDP packets received / rejected (for the status page)
static bool handleMeterPacket(const uint8_t* d, int len) {
  flexPktCount++;
  if (len < 28) { flexPktBad++; return false; }
  uint32_t cls = (uint32_t)d[12] << 24 | (uint32_t)d[13] << 16 | (uint32_t)d[14] << 8 | d[15];
  if (cls != 0x534C8002) { flexPktBad++; return false; }            // FlexRadio meter packet class
  int words = ((d[2] << 8) | d[3]);
  int end = min(len, words * 4);
  for (int i = 28; i + 3 < end; i += 4) {
    uint16_t id = (d[i] << 8) | d[i + 1];
    int16_t raw = (int16_t)((d[i + 2] << 8) | d[i + 3]);
    MeterDef* m = meterById(id, false);
    if (!m || m->kind == M_OTHER) continue;
    // Scaling by unit (as FlexLib): dBm / dBFS / SWR 1/128, volts and amps
    // 1/256, degrees C 1/64, RPM and fault bits unscaled.
    float v = raw / 128.0f;
    switch (m->kind) {
      case M_VPA: case M_VCPU: case M_PAAMPS: v = raw / 256.0f; break;
      case M_PATEMP: case M_FET1: case M_FET2: v = raw / 64.0f; break;
      case M_FAN: case M_PASTAT: v = raw; break;
      default: break;
    }
    switch (m->kind) {
      case M_LEVEL:   levelDbm[m->slice] = v; break;
      case M_FWD:     flex.fwdW = powf(10.0f, (v - 30.0f) / 10.0f); break;
      case M_SWR:     flex.swr = v; break;
      case M_MIC:     flex.micDb = v; break;
      case M_MICPEAK: flex.micPeakDb = v; break;
      case M_COMP:
        flex.compDb = v;
        if (transmitting) { compLo = isnan(compLo) ? v : min(compLo, v); compHi = isnan(compHi) ? v : max(compHi, v); }
        break;
      case M_VPA:     flex.supplyV = v; break;
      case M_VCPU:    flex.supplyCpuV = v; break;
      case M_PAAMPS:  flex.paAmps = v; break;
      case M_PATEMP:  flex.paTempC = v; break;
      case M_FET1:    fetC[0] = v; flex.fetTempC = isnan(fetC[1]) ? v : max(v, fetC[1]); break;
      case M_FET2:    fetC[1] = v; flex.fetTempC = isnan(fetC[0]) ? v : max(v, fetC[0]); break;
      case M_FAN:     flex.fanRpm = v; break;
      case M_PASTAT:  flex.paStatus = (uint16_t)raw; break;
      default: break;
    }
  }
  flex.meterMillis = millis();
  return true;
}

// ---- discovery ----
// VITA-49 packet, class 0x534CFFFF, payload "model=... serial=... ip=... ..."
static void handleDiscovery(const uint8_t* d, int len) {
  if (len <= 28) return;
  uint32_t cls = (uint32_t)d[12] << 24 | (uint32_t)d[13] << 16 | (uint32_t)d[14] << 8 | d[15];
  if (cls != 0x534CFFFF) return;
  static char txt[1100];
  int n = min(len - 28, (int)sizeof(txt) - 1);
  for (int i = 0; i < n; i++) txt[i] = d[28 + i] ? (char)d[28 + i] : ' ';
  txt[n] = 0;
  char ip[16];
  if (!kv(txt, "ip", ip, sizeof(ip)) || !ip[0]) return;
  int slot = -1, oldest = 0;
  for (int i = 0; i < FLEX_MAX_FOUND; i++) {
    if (found[i].seenMs && !strcmp(found[i].ip, ip)) { slot = i; break; }
    if (slot < 0 && !found[i].seenMs) slot = i;
  }
  if (slot < 0) {                                 // full: replace the stalest
    for (int i = 1; i < FLEX_MAX_FOUND; i++) if (found[i].seenMs < found[oldest].seenMs) oldest = i;
    slot = oldest;
  }
  FlexFound& f = found[slot];
  strlcpy(f.ip, ip, sizeof(f.ip));
  if (!kv(txt, "model", f.model, sizeof(f.model))) f.model[0] = 0;
  if (!kv(txt, "nickname", f.nickname, sizeof(f.nickname))) f.nickname[0] = 0;
  if (!kv(txt, "callsign", f.callsign, sizeof(f.callsign))) f.callsign[0] = 0;
  if (!kv(txt, "serial", f.serial, sizeof(f.serial))) f.serial[0] = 0;
  if (!kv(txt, "status", f.status, sizeof(f.status))) f.status[0] = 0;
  if (!kv(txt, "gui_client_stations", f.stations, sizeof(f.stations))) f.stations[0] = 0;
  f.seenMs = millis();
  if (!f.seenMs) f.seenMs = 1;
  if (f.serial[0] && !strcmp(f.ip, radioIp) && strcmp(f.serial, radioSerial)) {   // our radio
    strlcpy(radioSerial, f.serial, sizeof(radioSerial));
    updateFullScale();
    Serial.printf("Flex: serial %s, power scale %.0f W\n", radioSerial, flex.powerFullScaleW);
  }
}

int flexFoundCount() {
  int n = 0;
  uint32_t now = millis();
  for (auto& f : found) if (f.seenMs && now - f.seenMs > 20000) f.seenMs = 0;   // forget silent radios
  for (auto& f : found) if (f.seenMs) n++;
  return n;
}

const FlexFound* flexFound(int i) {
  for (auto& f : found) if (f.seenMs && i-- == 0) return &f;
  return nullptr;
}

const char* flexRadioIp() { return radioIp; }
bool flexRadioAutoPicked() { return autoPicked; }

// ---- connection ----
static void dropTcp(const char* why) {
  if (tcpUp) Serial.printf("Flex: disconnected (%s)\n", why);
  tcp.stop();
  tcpUp = false;
  resetModel();
}

static void tryConnect(int timeoutMs) {
  lastConnectTry = millis();
  Serial.printf("Flex: connecting to %s:4992\n", radioIp);
  if (!tcp.connect(radioIp, 4992, timeoutMs)) {
    Serial.println("Flex: API connection refused");
    connectFailed = true;
    return;
  }
  connectFailed = false;
  tcp.setNoDelay(true);
  tcpUp = true;
  resetModel();
  seq = 1;
  lastRxMs = lastKeepalive = millis();
  char cmd[40];
  snprintf(cmd, sizeof(cmd), "client udpport %d", FLEX_METER_PORT);
  send(cmd);
  infoSeq = seq; send("info");
  send("sub client all");
  send("sub slice all");
  send("sub tx all");
  send("sub meter all");
  Serial.println("Flex: connected");
}

void flexBegin() {
  beginMs = millis();                             // fresh grace period after every (re)connect
  begun = true;
  mudp.stop();
  mudp.begin(FLEX_METER_PORT);
  dudp.stop();
  dudp.begin(4992);                               // discovery broadcasts
  startPing();
}

void flexSetRadio(const char* ip, bool automatic) {
  if (!ip) ip = "";
  if (!strcmp(ip, radioIp)) { autoPicked = automatic; return; }
  Serial.printf("Flex: radio set to '%s'%s\n", ip, automatic ? " (auto)" : "");
  dropTcp("radio changed");
  stopPing();
  strlcpy(radioIp, ip, sizeof(radioIp));
  if (!radioAddr.fromString(radioIp)) radioAddr = IPAddress();
  autoPicked = automatic;
  flex.model[0] = flex.nickname[0] = 0;
  radioSerial[0] = 0;
  updateFullScale();
  connectFailed = false;
  lastConnectTry = 0;
  beginMs = millis();
  if (begun && WiFi.status() == WL_CONNECTED) startPing();
}

void flexWifiLost() {
  dropTcp("Wi-Fi lost");
}

static FlexState computeState() {
  if (WiFi.status() != WL_CONNECTED) return FLEX_NO_WIFI;
  if (!radioIp[0]) return FLEX_NO_RADIO;
  if (tcpUp) {
    bool operatorOn = false;
    for (int i = 0; i < MAX_CLIENTS; i++) if (clients[i] && clientGui[i]) operatorOn = true;
    for (auto& s : slices) if (s.inUse) operatorOn = true;
    if (!operatorOn) return FLEX_STANDBY;
    return transmitting ? FLEX_TX : FLEX_RX;
  }
  if (pingRecentlyOk()) return connectFailed ? FLEX_NO_API : FLEX_CHECKING;
  if (millis() - beginMs < 8000) return FLEX_CHECKING;   // give ping a chance first
  return FLEX_OFF;
}

// Slice picked with the SLICE button. The radio is also asked to make it
// active; until the operator picks another slice elsewhere, it stays shown
// even if the radio keeps a different one active for SmartSDR.
static int preferIdx = -1, lastActiveIdx = -1, shownIdx = -1;

static void pickSlice() {
  int active = -1;
  for (int i = 0; i < MAX_SLICES && active < 0; i++) if (slices[i].inUse && slices[i].active) active = i;
  if (active != lastActiveIdx) {
    if (active >= 0 && active != preferIdx) preferIdx = -1;   // operator chose a slice elsewhere
    lastActiveIdx = active;
  }
  if (preferIdx >= 0 && !slices[preferIdx].inUse) preferIdx = -1;

  int pick = -1;
  for (int i = 0; i < MAX_SLICES && pick < 0; i++) if (slices[i].inUse && transmitting && slices[i].tx) pick = i;
  if (pick < 0) pick = preferIdx;
  if (pick < 0) pick = active;
  for (int i = 0; i < MAX_SLICES && pick < 0; i++) if (slices[i].inUse) pick = i;
  flex.haveSlice = pick >= 0;
  shownIdx = pick;
  if (pick < 0) { flex.sDbm = NAN; return; }
  const Slice& s = slices[pick];
  flex.sliceLetter = s.letter;
  strlcpy(flex.mode, s.mode, sizeof(flex.mode));
  flex.freqMHz = s.freq;
  flex.sDbm = levelDbm[pick];
  // Station name of the SmartSDR that owns this slice; else the first GUI client.
  flex.station[0] = 0;
  int ci = -1;
  for (int i = 0; i < MAX_CLIENTS && ci < 0; i++) if (s.owner && clients[i] == s.owner && clientStation[i][0]) ci = i;
  for (int i = 0; i < MAX_CLIENTS && ci < 0; i++) if (clients[i] && clientGui[i] && clientStation[i][0]) ci = i;
  if (ci >= 0) strlcpy(flex.station, clientStation[ci], sizeof(flex.station));
}

// ---- tuning ----
// The knob sets a target; only the newest one is sent, at most every 50 ms,
// so a fast spin never builds up a queue of stale frequencies.
static double tuneTarget = 0, tuneSent = 0;
static int tuneIdx = -1;
static uint32_t tuneSentMs = 0;
static const uint32_t TUNE_GAP_MS = 50;

bool flexSliceLocked() { return shownIdx >= 0 && slices[shownIdx].locked; }

bool flexCanTune() {
  return ENABLE_RADIO_CONTROL && setupRadioControl() && tcpUp && flex.state == FLEX_RX && !transmitting &&
         shownIdx >= 0 && !slices[shownIdx].locked;
}

void flexTuneTo(double mhz) {
  if (!flexCanTune() || mhz <= 0) return;
  tuneTarget = mhz;
  tuneIdx = shownIdx;
}

bool flexTuneBusy() {
  if (tuneIdx < 0) return false;
  if (fabs(tuneTarget - tuneSent) > 5e-7) return true;            // not sent yet
  return millis() - tuneSentMs < 300;                             // give the radio time to accept it
}

static void pumpTune() {
  if (tuneIdx < 0) return;
  if (tuneIdx != shownIdx || !flexCanTune()) { tuneIdx = -1; return; }   // slice changed / TX / lock
  if (fabs(tuneTarget - tuneSent) <= 5e-7) return;
  if (millis() - tuneSentMs < TUNE_GAP_MS) return;
  char cmd[40];
  snprintf(cmd, sizeof(cmd), "slice tune %d %.6f", tuneIdx, tuneTarget);
  if (sendControl(cmd)) { tuneSent = tuneTarget; tuneSentMs = millis(); }
}

int flexOpenSlices() {
  int n = 0;
  for (auto& s : slices) if (s.inUse) n++;
  return n;
}

bool flexNextSlice() {
  // A locked slice can't be tuned, but you can still move off it.
  if (!ENABLE_RADIO_CONTROL || !setupRadioControl() || !tcpUp || flex.state != FLEX_RX || transmitting || shownIdx < 0) return false;
  for (int k = 1; k < MAX_SLICES; k++) {
    int i = (shownIdx + k) % MAX_SLICES;
    if (!slices[i].inUse) continue;
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "slice set %d active=1", i);
    if (!sendControl(cmd)) return false;
    preferIdx = i;
    tuneIdx = -1;                                 // a pending target belonged to the old slice
    pickSlice();
    return true;
  }
  return false;
}

const char* flexControlError() {
  if (ctlErr[0] && millis() - ctlErrMs > 3000) ctlErr[0] = 0;
  return ctlErr;
}

bool flexLoop() {
  if (!begun) return false;
  bool changed = false;
  uint32_t now = millis();
  bool wifi = WiFi.status() == WL_CONNECTED;

  // Try the API when ping answers. A connect attempt blocks for up to 2 s, so
  // without a ping answer only try (every 20 s) if this radio has never
  // answered ping - i.e. ping may be blocked - not when it has simply gone off.
  bool pingOk = pingRecentlyOk();
  if (wifi && radioIp[0] && !tcpUp && (pingOk || !everPinged) &&
      (lastConnectTry == 0 || now - lastConnectTry > (pingOk ? 5000u : 20000u)))
    tryConnect(pingOk ? 2000 : 1000);           // a radio on the LAN answers well within 1 s

  now = millis();                                 // tryConnect() may have taken a while
  if (tcpUp) {
    static char line[4096];
    static size_t n = 0;
    static uint8_t chunk[512];
    int budget = 8192;                            // bytes per loop: don't starve the display
    int avail;
    while (budget > 0 && (avail = tcp.available()) > 0) {
      int r = tcp.read(chunk, min(min(avail, (int)sizeof(chunk)), budget));
      if (r <= 0) break;
      budget -= r;
      for (int k = 0; k < r; k++) {
        char c = (char)chunk[k];
        if (c == '\n' || c == '\r') {
          if (n) { line[n] = 0; handleLine(line); changed = true; }
          n = 0;
          continue;
        }
        if (n >= sizeof(line) - 1) {
          // Line full. A long meter list is handed over in pieces, cut after the
          // last complete '#' field, so no meter definitions are lost. Any other
          // over-long line is parsed as far as it fits.
          size_t pre = meterPrefixLen(line, n);
          line[n] = 0;
          char* h = pre ? strrchr(line + pre, '#') : nullptr;
          if (h) {
            size_t keep = n - (size_t)(h + 1 - line);
            *h = 0;
            handleLine(line);
            memmove(line + pre, h + 1, keep);
            n = pre + keep;
          }
        }
        if (n < sizeof(line) - 1) line[n++] = c;
      }
    }
    if (!tcp.connected()) dropTcp("closed by radio");
    else if ((int32_t)(millis() - lastRxMs) > 15000) dropTcp("no data for 15 s");
    else if (now - lastKeepalive > 5000) { lastKeepalive = now; send("ping"); }
  }

  if (wifi) {
    static uint8_t pkt[1500];
    int len;
    while ((len = mudp.parsePacket()) > 0) {
      int r = mudp.read(pkt, sizeof(pkt));
      // Only our radio's meters: another radio (or another program's session)
      // sending to this port uses different meter numbers and would mix in
      // wrong readings.
      IPAddress from = mudp.remoteIP();
      if (from != radioAddr) {
        static uint32_t lastForeign = 0;
        if (millis() - lastForeign > 60000) {
          lastForeign = millis();
          Serial.printf("Flex: ignoring meter packets from %s\n", from.toString().c_str());
        }
        continue;
      }
      if (r > 0 && tcpUp && handleMeterPacket(pkt, r)) { lastRxMs = millis(); changed = true; }
    }
  }

  if (wifi) {
    static uint8_t dpkt[1500];
    int len;
    while ((len = dudp.parsePacket()) > 0) {
      int r = dudp.read(dpkt, sizeof(dpkt));
      handleDiscovery(dpkt, r);
    }
    // Nothing chosen and exactly one radio on the network: use it.
    if ((!radioIp[0] || autoPicked) && flexFoundCount() == 1 && strcmp(flexFound(0)->ip, radioIp))
      flexSetRadio(flexFound(0)->ip, true);
  }

  if (tcpUp) pickSlice();
  FlexState st = computeState();
  pumpTune();

  // Operator on but no meter data for 4 s (the radio sometimes does not start the
  // stream on the first request): ask for it again. Harmless if it was only quiet.
  static uint32_t lastMeterAsk = 0;
  if (tcpUp && (st == FLEX_RX || st == FLEX_TX) && now - lastConnectTry > 4000 &&
      (int32_t)(millis() - flex.meterMillis) > 4000 && now - lastMeterAsk > 10000) {
    Serial.println("Flex: no meter data, asking again");
    lastMeterAsk = now;
    char cmd[40];
    snprintf(cmd, sizeof(cmd), "client udpport %d", FLEX_METER_PORT);
    send(cmd);
    send("sub meter all");
  }
  if (st != flex.state) { flex.state = st; changed = true; }
  return changed;
}
