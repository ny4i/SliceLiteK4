// FlexRadio SmartSDR API client (read-only, non-GUI).
//
// - Pings the radio to tell "powered off" from "on but idle".
// - Connects to TCP 4992 as a non-GUI client (does not use a SmartSDR slot,
//   never sends anything that changes the radio).
// - Follows slice, client, interlock (TX) and meter status messages.
// - Receives meter values as VITA-49 UDP packets on FLEX_METER_PORT.
// - Listens for radio discovery broadcasts (UDP 4992) to build a pick list.

#include "Flex.h"
#include "config.h"
#include <WiFi.h>
#include <WiFiUdp.h>
#include <math.h>
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"

FlexInfo flex;

static char radioIp[16] = "";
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
static volatile uint32_t pingFails = 0;
static void onPingTimeout(esp_ping_handle_t, void*) { pingFails++; }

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
  cbs.on_ping_timeout = onPingTimeout;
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
  bool inUse = false, active = false, tx = false;
  char letter = 'A';
  char mode[8] = "";
  double freq = 0;
};
static const int MAX_SLICES = 8;
static Slice slices[MAX_SLICES];
static float levelDbm[MAX_SLICES];

static const int MAX_CLIENTS = 8;
static uint32_t clients[MAX_CLIENTS];
static char clientStation[MAX_CLIENTS][24];

static bool transmitting = false;

enum MeterKind : uint8_t { M_OTHER = 0, M_LEVEL, M_FWD, M_SWR, M_MIC, M_MICPEAK };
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

static void resetModel() {
  for (auto& s : slices) s = Slice();
  for (auto& l : levelDbm) l = NAN;
  for (int i = 0; i < MAX_CLIENTS; i++) { clients[i] = 0; clientStation[i][0] = 0; }
  meterCount = 0;
  transmitting = false;
  flex.haveSlice = false;
  flex.sDbm = flex.fwdW = flex.swr = flex.micDb = flex.micPeakDb = NAN;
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
    if (slot >= 0) { clients[slot] = 0; clientStation[slot][0] = 0; }
    return;
  }
  if (!conn) return;
  if (slot < 0) slot = freeSlot;
  if (slot < 0) return;
  clients[slot] = h;
  char v[24];
  if (kv(msg, "station", v, sizeof(v)) && v[0]) strlcpy(clientStation[slot], v, sizeof(clientStation[slot]));
}

static void handleInterlock(const char* msg) {
  char v[24];
  if (!kv(msg, "state", v, sizeof(v))) return;
  // Switch as soon as PTT is requested rather than waiting for the radio to
  // finish its TX sequencing; stay in TX until it is back in receive.
  if (!strcmp(v, "PTT_REQUESTED") || !strcmp(v, "TRANSMITTING") || !strcmp(v, "UNKEY_REQUESTED"))
    transmitting = true;
  else
    transmitting = false;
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
}

// "meter 12.src=TX-#12.num=1#12.nam=FWDPWR#..."  or  "meter 12 removed"
static void handleMeter(const char* msg) {
  const char* p = msg + 6;
  if (strstr(p, "removed")) {
    uint16_t id = atoi(p);
    for (int i = 0; i < meterCount; i++) if (meters[i].id == id) { meters[i] = meters[--meterCount]; break; }
    return;
  }
  uint16_t touched[16]; int nt = 0;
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
          bool seen = false;
          for (int i = 0; i < nt; i++) if (touched[i] == id) seen = true;
          if (!seen && nt < 16) touched[nt++] = id;
        }
      }
    }
    if (!end) break;
    p = end + 1;
  }
  for (int i = 0; i < nt; i++) { MeterDef* m = meterById(touched[i], false); if (m) classify(*m); }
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
  if (kv(body, "serial", v, sizeof(v)) && v[0]) strlcpy(radioSerial, v, sizeof(radioSerial));
  updateFullScale();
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

// ---- VITA-49 meter packets ----
static uint32_t pktCount = 0, pktBad = 0;
static bool handleMeterPacket(const uint8_t* d, int len) {
  pktCount++;
  if (len < 28) { pktBad++; return false; }
  uint32_t cls = (uint32_t)d[12] << 24 | (uint32_t)d[13] << 16 | (uint32_t)d[14] << 8 | d[15];
  if (cls != 0x534C8002) { pktBad++; return false; }            // FlexRadio meter packet class
  int words = ((d[2] << 8) | d[3]);
  int end = min(len, words * 4);
  for (int i = 28; i + 3 < end; i += 4) {
    uint16_t id = (d[i] << 8) | d[i + 1];
    int16_t raw = (int16_t)((d[i + 2] << 8) | d[i + 3]);
    MeterDef* m = meterById(id, false);
    if (!m || m->kind == M_OTHER) continue;
    float v = raw / 128.0f;                       // dBm, dBFS and SWR all use 1/128
    switch (m->kind) {
      case M_LEVEL:   levelDbm[m->slice] = v; break;
      case M_FWD:     flex.fwdW = powf(10.0f, (v - 30.0f) / 10.0f); break;
      case M_SWR:     flex.swr = v; break;
      case M_MIC:     flex.micDb = v; break;
      case M_MICPEAK: flex.micPeakDb = v; break;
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

static void tryConnect() {
  lastConnectTry = millis();
  Serial.printf("Flex: connecting to %s:4992\n", radioIp);
  if (!tcp.connect(radioIp, 4992, 2000)) {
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
  if (!begun) { beginMs = millis(); begun = true; }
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
    for (int i = 0; i < MAX_CLIENTS; i++) if (clients[i]) operatorOn = true;
    for (auto& s : slices) if (s.inUse) operatorOn = true;
    if (!operatorOn) return FLEX_STANDBY;
    return transmitting ? FLEX_TX : FLEX_RX;
  }
  if (pingRecentlyOk()) return connectFailed ? FLEX_NO_API : FLEX_CHECKING;
  if (!everPinged && millis() - beginMs < 8000) return FLEX_CHECKING;
  return FLEX_OFF;
}

static void pickSlice() {
  int pick = -1;
  for (int i = 0; i < MAX_SLICES && pick < 0; i++) if (slices[i].inUse && transmitting && slices[i].tx) pick = i;
  for (int i = 0; i < MAX_SLICES && pick < 0; i++) if (slices[i].inUse && slices[i].active) pick = i;
  for (int i = 0; i < MAX_SLICES && pick < 0; i++) if (slices[i].inUse) pick = i;
  flex.haveSlice = pick >= 0;
  if (pick < 0) { flex.sDbm = NAN; return; }
  const Slice& s = slices[pick];
  flex.sliceLetter = s.letter;
  strlcpy(flex.mode, s.mode, sizeof(flex.mode));
  flex.freqMHz = s.freq;
  flex.sDbm = levelDbm[pick];
  flex.station[0] = 0;
  for (int i = 0; i < MAX_CLIENTS; i++) if (clients[i] && clientStation[i][0]) { strlcpy(flex.station, clientStation[i], sizeof(flex.station)); break; }
}

bool flexLoop() {
  if (!begun) return false;
  bool changed = false;
  uint32_t now = millis();
  bool wifi = WiFi.status() == WL_CONNECTED;

  // Try the API when ping answers; also every 20 s without it, in case ping is blocked.
  if (wifi && radioIp[0] && !tcpUp && (lastConnectTry == 0 || now - lastConnectTry > (pingRecentlyOk() ? 5000u : 20000u)))
    tryConnect();

  now = millis();                                 // tryConnect() may have taken a while
  if (tcpUp) {
    static char line[4096];
    static size_t n = 0;
    static bool overflow = false;
    int budget = 4096;                            // don't starve the display
    while (tcp.available() && budget-- > 0) {
      char c = tcp.read();
      if (c == '\n' || c == '\r') {
        if (n) { line[n] = 0;   // an over-long line is parsed as far as it fits
        handleLine(line); changed = true; }
        n = 0; overflow = false;
      } else if (n < sizeof(line) - 1) line[n++] = c;
      else overflow = true;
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
      if (tcpUp && handleMeterPacket(pkt, r)) { lastRxMs = millis(); changed = true; }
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
  if (st != flex.state) { flex.state = st; changed = true; }
  return changed;
}
