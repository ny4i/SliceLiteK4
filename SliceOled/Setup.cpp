#include "Setup.h"
#include "K4.h"
#include "config.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <DNSServer.h>

static WebServer server(80);
static Preferences prefs;
static bool serverStarted = false;
static String defaultRadio;
static String source = "none";     // where the current radio came from: saved / default / auto / none
static bool radioControl = false;   // knob tuning switch (saved in flash, off until turned on)

// ---- Wi-Fi details: saved on the display (web page), else built in (secrets.h) ----
static String wifiSsid, wifiPass, wifiSource;   // wifiSource: saved / firmware / ""
static DNSServer dns;
static bool apOn = false;
static char apName[24] = "";
static uint32_t pendingConnectMs = 0, pendingRestartMs = 0;
static bool joinRequested = false;
static volatile uint8_t lastFailReason = 0;      // last station disconnect reason (0 = none)
static volatile bool reasonLogged = true;

static const char* failText(uint8_t r) {
  switch (r) {
    case 0:   return "";
    case 2: case 15: case 202: case 204:
      return "Wrong password?";
    case 201: case 210: case 211: case 212:
      return "Network not found. Is it a 2.4 GHz network, and in range?";
    default:  return "Could not join the network.";
  }
}

static bool unset(const char* s) { return !s || !*s || !strcmp(s, "your-network-name"); }

// Networks from the last scan, as a JSON array, so the page gets a list at once.
static String netsJson = "[]";
static bool scanBusy = false;

static void jsonStr(String& out, const char* s);
static void collectScan(int n) {
  String j = "[";
  int shown = 0;
  for (int i = 0; i < n && shown < 25; i++) {
    String name = WiFi.SSID(i);
    if (!name.length()) continue;
    if (name == wifiSsid) {
      Serial.printf("Wi-Fi target scan: auth=%d rssi=%d channel=%ld bssid=%s\n",
                    (int)WiFi.encryptionType(i), WiFi.RSSI(i), (long)WiFi.channel(i),
                    WiFi.BSSIDstr(i).c_str());
    }
    bool dup = false;                               // same name seen with a stronger signal
    for (int k = 0; k < n; k++)
      if (k != i && WiFi.SSID(k) == name && (WiFi.RSSI(k) > WiFi.RSSI(i) || (WiFi.RSSI(k) == WiFi.RSSI(i) && k < i))) { dup = true; break; }
    if (dup) continue;
    if (shown++) j += ',';
    j += "{\"ssid\":"; jsonStr(j, name.c_str());
    j += ",\"rssi\":"; j += String(WiFi.RSSI(i));
    j += ",\"open\":"; j += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false";
    j += '}';
  }
  j += "]";
  netsJson = j;
  WiFi.scanDelete();
  Serial.printf("Wi-Fi scan: %d networks\n", shown);
}

void setupLoadWifi(const char* fwSsid, const char* fwPass) {
  static bool hooked = false;
  if (!hooked) {
    hooked = true;
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t info) {
      lastFailReason = info.wifi_sta_disconnected.reason;
      reasonLogged = false;
    }, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    WiFi.onEvent([](WiFiEvent_t, WiFiEventInfo_t) { lastFailReason = 0; }, ARDUINO_EVENT_WIFI_STA_GOT_IP);
  }
  prefs.begin("sliceoled", true);
  wifiSsid = prefs.getString("wssid", "");
  wifiPass = prefs.getString("wpass", "");
  prefs.end();
  if (wifiSsid.length()) wifiSource = "saved";
  else if (!unset(fwSsid)) { wifiSsid = fwSsid; wifiPass = fwPass ? fwPass : ""; wifiSource = "firmware"; }
  else { wifiSsid = ""; wifiPass = ""; wifiSource = ""; }
}

bool setupHaveWifi() { return wifiSsid.length() > 0; }
bool setupTakeJoinRequest() {
  bool r = joinRequested;
  joinRequested = false;
  if (r) lastFailReason = 0;                      // fresh attempt: forget the old reason
  return r;
}
const char* setupWifiSsid() { return wifiSsid.c_str(); }
const char* setupWifiPass() { return wifiPass.c_str(); }
bool setupApActive() { return apOn; }
const char* setupApName() { return apName; }

// The display's own open Wi-Fi network for first-time setup. Phones that join it
// are sent to the setup page (captive portal). Keeps trying the home network
// at the same time if one is set.
void setupStartAp() {
  if (apOn) return;
  uint64_t mac = ESP.getEfuseMac();
  snprintf(apName, sizeof(apName), "SliceOled-%02X%02X", (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));
  // AP + station: the station side is needed to scan for networks (and to keep
  // trying the home network). Scan once now, before any phone has joined, so
  // the setup page has a list straight away.
  WiFi.mode(WIFI_AP_STA);
  int n = WiFi.scanNetworks(false);
  if (n >= 0) collectScan(n);
  WiFi.softAP(apName);
  delay(100);
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());
  apOn = true;
  Serial.printf("Wi-Fi setup network '%s' started, page at http://%s/\n", apName, WiFi.softAPIP().toString().c_str());
  setupBegin();
}

void setupStopAp() {
  if (!apOn) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apOn = false;
  Serial.println("Wi-Fi setup network stopped");
}

// ---- saved setting ----
static void applySaved() {
  prefs.begin("sliceoled", true);
  String ip = prefs.getString("ip", "");
  prefs.end();
  if (ip.length())                { k4SetRadio(ip.c_str()); source = "saved"; }
  else if (defaultRadio.length()) { k4SetRadio(defaultRadio.c_str()); source = "default"; }
  else                            { k4SetRadio(""); source = "none"; }
}

void setupLoadRadio(const char* defaultIp) {
  defaultRadio = defaultIp ? defaultIp : "";
  applySaved();
}

// ---- JSON helpers ----
static void jsonStr(String& out, const char* s) {
  out += '"';
  for (; *s; s++) {
    char c = *s;
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if ((uint8_t)c < 0x20) out += ' ';
    else out += c;
  }
  out += '"';
}
static void jsonKV(String& out, const char* k, const char* v, bool comma = true) {
  jsonStr(out, k); out += ':'; jsonStr(out, v); if (comma) out += ',';
}

static const char* stateText(K4State s) {
  switch (s) {
    case K4_NO_WIFI:  return "No Wi-Fi";
    case K4_CHECKING: return "Looking for the radio";
    case K4_OFF:      return "K4 CAT port unavailable";
    case K4_NO_API:   return "Connected - waiting for K4 status";
    case K4_STANDBY:  return "Connected - standby";
    case K4_RX:       return "Connected - receiving";
    case K4_TX:       return "Connected - transmitting";
    case K4_NO_RADIO: return "No radio chosen";
  }
  return "";
}

// ---- handlers ----
static void sendStatus() {
  if (k4RadioAutoPicked()) source = "auto";
  String j = "{";
  jsonKV(j, "ip", k4RadioIp());
  jsonKV(j, "source", source.c_str());
  jsonKV(j, "defaultIp", defaultRadio.c_str());
  jsonKV(j, "state", stateText(k4.state));
  jsonKV(j, "model", k4.model);
  jsonKV(j, "nickname", k4.nickname);
  jsonKV(j, "display", WiFi.localIP().toString().c_str());
  jsonKV(j, "wifiSsid", wifiSsid.c_str());
  jsonKV(j, "wifiSource", wifiSource.c_str());
  jsonKV(j, "wifiState", WiFi.status() == WL_CONNECTED ? "connected" : (setupHaveWifi() ? "connecting" : "not set"));
  j += "\"wifiRssi\":"; j += WiFi.status() == WL_CONNECTED ? String(WiFi.RSSI()) : "null"; j += ',';
  jsonKV(j, "apName", apOn ? apName : "");
  jsonKV(j, "wifiError", WiFi.status() == WL_CONNECTED ? "" : failText(lastFailReason));
  j += "\"vfoBuilt\":"; j += ENABLE_RADIO_CONTROL ? "true" : "false"; j += ',';
  j += "\"vfo\":"; j += setupRadioControl() ? "true" : "false"; j += ',';
  char num[24];
  snprintf(num, sizeof(num), "%.1f", k4.sDbm);
  j += "\"sDbm\":\""; j += num; j += "\",";
  j += "\"sZeroBars\":"; j += k4.sZeroBars ? "true" : "false"; j += ',';
  j += "\"responseAgeMs\":"; j += String((long)(millis() - k4.responseMillis)); j += ',';
  auto num1 = [&](const char* k, float v, const char* fmt) {
    char b[24]; snprintf(b, sizeof(b), fmt, v);
    j += '"'; j += k; j += "\":"; j += isnan(v) ? "null" : b; j += ',';
  };
  num1("supplyV", k4.supplyV, "%.2f");
  num1("paTempC", k4.paTempC, "%.1f");
  num1("paAmps", k4.paAmps, "%.1f");
  num1("lpaTempC", k4.lpaTempC, "%.1f");
  num1("compDb", k4.compDb, "%.1f");
  j += "\"paStatus\":"; j += String(k4.paStatus); j += ',';
  j += "\"catResponses\":"; j += String(k4ResponseCount); j += ',';
  j += "\"found\":[";
  int n = k4FoundCount();
  for (int i = 0; i < n; i++) {
    const K4Found* f = k4Found(i);
    if (!f) break;
    if (i) j += ',';
    j += '{';
    jsonKV(j, "ip", f->ip);
    jsonKV(j, "model", f->model);
    jsonKV(j, "nickname", f->nickname);
    jsonKV(j, "callsign", f->callsign);
    jsonKV(j, "serial", f->serial);
    jsonKV(j, "status", f->status);
    jsonKV(j, "stations", f->stations, false);
    j += '}';
  }
  j += "]}";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

static void setRadio() {
  String ip = server.arg("ip");
  ip.trim();
  IPAddress a;
  if (!a.fromString(ip) || a == IPAddress(0, 0, 0, 0)) {
    server.send(400, "text/plain", "That is not a valid IP address (example: 192.168.1.50).");
    return;
  }
  ip = a.toString();
  prefs.begin("sliceoled", false);
  prefs.putString("ip", ip);
  prefs.end();
  k4SetRadio(ip.c_str());
  source = "saved";
  server.send(200, "text/plain", "ok");
}

// ---- knob tuning switch ----
void setupLoadOptions() {
  prefs.begin("sliceoled", true);
  radioControl = ENABLE_RADIO_CONTROL && prefs.getBool("vfo", false);
  prefs.end();
  Serial.printf("Knob tuning: %s\n", radioControl ? "on" : (ENABLE_RADIO_CONTROL ? "off (turn on on the setup page)" : "not in this build"));
}

bool setupRadioControl() { return ENABLE_RADIO_CONTROL && radioControl; }

static void setVfo() {
  if (!ENABLE_RADIO_CONTROL) {
    server.send(400, "text/plain", "This firmware was built without knob tuning.");
    return;
  }
  bool on = server.arg("on") == "1";
  prefs.begin("sliceoled", false);
  prefs.putBool("vfo", on);
  prefs.end();
  radioControl = on;
  Serial.printf("Knob tuning turned %s on the setup page\n", on ? "on" : "off");
  server.send(200, "text/plain", "ok");
}

static void forgetRadio() {
  prefs.begin("sliceoled", false);
  prefs.remove("ip");
  prefs.end();
  applySaved();
  server.send(200, "text/plain", "ok");
}

static void setWifi() {
  String ssid = server.arg("ssid"), pass = server.arg("pass");
  ssid.trim();
  if (ssid.length() < 1 || ssid.length() > 32) {
    server.send(400, "text/plain", "Please enter the Wi-Fi network name.");
    return;
  }
  if (pass.length() && (pass.length() < 8 || pass.length() > 63)) {
    server.send(400, "text/plain", "Wi-Fi passwords are 8 to 63 characters (or empty for an open network).");
    return;
  }
  if (pendingConnectMs) { server.send(200, "text/plain", "ok"); return; }   // double tap
  prefs.begin("sliceoled", false);
  prefs.putString("wssid", ssid);
  prefs.putString("wpass", pass);
  prefs.end();
  wifiSsid = ssid; wifiPass = pass; wifiSource = "saved";
  server.send(200, "text/plain", "ok");
  pendingConnectMs = millis() + 500;              // let the reply go out first
}

static void forgetWifi() {
  prefs.begin("sliceoled", false);
  prefs.remove("wssid");
  prefs.remove("wpass");
  prefs.end();
  server.send(200, "text/plain", "ok");
  pendingRestartMs = millis() + 500;              // start again with the built-in details (or setup mode)
}

static void scanWifi() {
  int n = WiFi.scanComplete();
  if (scanBusy && n >= 0) { collectScan(n); scanBusy = false; }
  else if (scanBusy && n == WIFI_SCAN_FAILED) scanBusy = false;
  if (server.hasArg("fresh") && !scanBusy) {
    WiFi.scanDelete();
    scanBusy = WiFi.scanNetworks(true) == WIFI_SCAN_RUNNING;
  }
  String j = "{\"scanning\":";
  j += scanBusy ? "true" : "false";
  j += ",\"networks\":"; j += netsJson; j += '}';
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", j);
}

static const char PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>SliceOled setup</title>
<style>
:root{--bg:#f6f5f1;--card:#fff;--text:#2c2c2a;--muted:#6f6e69;--line:#e2e0d8;--accent:#1d9e75;--warn:#c4513a}
@media(prefers-color-scheme:dark){:root{--bg:#1b1b1a;--card:#262624;--text:#f1efe8;--muted:#a3a199;--line:#3a3a37;--accent:#5dcaa5;--warn:#f09595}}
*{box-sizing:border-box}body{margin:0;font:16px/1.45 system-ui,-apple-system,Segoe UI,sans-serif;background:var(--bg);color:var(--text)}
main{max-width:640px;margin:0 auto;padding:20px 16px 40px}h1{font-size:1.4rem;margin:0 0 4px}
h2{font-size:1rem;margin:24px 0 8px;color:var(--muted);font-weight:600;text-transform:uppercase;letter-spacing:.04em}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px 16px;margin:8px 0}
.row{display:flex;gap:12px;align-items:center;justify-content:space-between;flex-wrap:wrap}
.muted{color:var(--muted);font-size:.9rem}.big{font-size:1.15rem;font-weight:600}
button{font:inherit;padding:8px 14px;border-radius:8px;border:1px solid var(--accent);background:var(--accent);color:#fff;cursor:pointer}
button.ghost{background:transparent;color:var(--accent)}button:disabled{opacity:.5;cursor:default}
input{font:inherit;padding:8px 10px;border-radius:8px;border:1px solid var(--line);background:var(--bg);color:var(--text);flex:1;min-width:180px}
.tag{display:inline-block;font-size:.8rem;padding:1px 8px;border-radius:99px;border:1px solid var(--line);color:var(--muted);margin-left:6px}
.net{display:flex;justify-content:space-between;width:100%;margin-top:6px;background:transparent;color:var(--text);border:1px solid var(--line);text-align:left}
.net.sel{border-color:var(--accent);color:var(--accent)}
.cur{border-color:var(--accent)}#msg,.msg{min-height:1.4em;color:var(--warn);margin-top:6px}
</style></head><body><main>
<h1>SliceOled setup</h1>
<div class="muted">Choose which Elecraft K4 the display shows.</div>

<div class="card" id="apNote" hidden><b>Wi-Fi setup.</b> Choose your Wi-Fi network below. The display will
join it and this setup network will close after a minute. Then reconnect this phone or computer to your
normal Wi-Fi and open <b>http://sliceoled.local/</b> or the address shown on the display.</div>

<h2>Wi-Fi</h2>
<div class="card"><div class="row">
<div><div class="big" id="wifiName">-</div><div class="muted" id="wifiState"></div></div>
<button class="ghost" id="wforget" title="Remove the Wi-Fi details saved on the display">Forget Wi-Fi</button>
</div>
<form id="wf" style="margin-top:12px">
<div class="row"><input id="ssid" placeholder="Wi-Fi network name" autocomplete="off">
<button type="button" class="ghost" id="scan">Find networks</button></div>
<div id="nets"></div>
<div class="row" style="margin-top:8px"><input id="pass" type="password" placeholder="Wi-Fi password" autocomplete="off"
 autocapitalize="off" autocorrect="off" spellcheck="false">
<button>Save and connect</button></div>
<label class="muted" style="display:block;margin-top:6px"><input type="checkbox" id="showpw" style="flex:none;min-width:0;width:auto;margin-right:6px">Show password</label>
<div class="muted" style="margin-top:6px">2.4 GHz networks only. Saved on the display.</div>
</form><div id="wmsg" class="msg"></div></div>

<h2>Current radio</h2>
<div class="card cur"><div class="row">
<div><div class="big" id="curName">-</div><div class="muted" id="curState"></div></div>
<button class="ghost" id="forget" title="Go back to the built-in default">Forget saved</button>
</div></div>

<h2>Knob tuning (VFO mode)</h2>
<div class="card" id="vfoCard"><label class="row" style="cursor:pointer">
<span><span class="big">Let the knob tune the radio</span><br>
<span class="muted" id="vfoState">Off</span></span>
<input type="checkbox" id="vfo" style="flex:none;min-width:0;width:22px;height:22px;accent-color:var(--accent)"></label>
<div class="muted" style="margin-top:8px" id="vfoHelp">Off: the display only reads the radio and can't change anything on it.
K4 knob tuning is not available in this build.</div>
<div id="vmsg" class="msg"></div></div>

<h2>Radios found on this network</h2>
<div id="found"><div class="card muted">Listening...</div></div>
<div class="muted">Radios announce themselves by broadcast, which usually stops at a router.
A radio on another subnet or VLAN will not appear here: type its IP below instead.</div>

<h2>Type an IP address</h2>
<div class="card"><form id="f" class="row">
<input id="ip" inputmode="decimal" placeholder="e.g. 192.168.1.50" autocomplete="off">
<button>Use this IP</button></form><div id="msg"></div></div>
</main>
<script>
const $=id=>document.getElementById(id);
function el(t,c,txt){const e=document.createElement(t);if(c)e.className=c;if(txt!=null)e.textContent=txt;return e}
async function post(url,body){
  const r=await fetch(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
  const t=await r.text(); $('msg').textContent=r.ok?'':t; if(r.ok)load();
}
function use(ip){post('/api/radio','ip='+encodeURIComponent(ip))}
async function load(){
  let s; try{s=await (await fetch('/api/status')).json()}catch(e){return}
  const name=[s.nickname,s.model].filter(Boolean).join('  ');
  $('curName').textContent=s.ip?(s.ip+(name?'  -  '+name:'')):'None chosen';
  const src={saved:'saved on this display',default:'built-in default',auto:'picked automatically (only radio found)',none:''}[s.source]||'';
  $('curState').textContent=s.state+(src?'  ·  '+src:'');
  $('forget').disabled=s.source!=='saved';
  $('apNote').hidden=!s.apName;
  $('wifiName').textContent=s.wifiSsid||'No Wi-Fi network set';
  $('wifiState').textContent={connected:'connected',connecting:'connecting...','not set':'choose a network below'}[s.wifiState]
    +({saved:'  ·  saved on this display',firmware:'  ·  built into the firmware'}[s.wifiSource]||'')
    +(Number.isFinite(s.wifiRssi)?'  ·  '+s.wifiRssi+' dBm':'');
  $('wforget').disabled=s.wifiSource!=='saved';
  if(!vfoBusy){
    $('vfo').checked=!!s.vfo; $('vfo').disabled=!s.vfoBuilt;
    $('vfoState').textContent=!s.vfoBuilt?'Not available: this firmware was built read-only':(s.vfo?'On: tap the Radio screen to tune':'Off: the display only reads the radio');
  }
  if(s.apName&&!scanned){scanned=true;scan(false)}
  const box=$('found'); box.textContent='';
  if(!s.found.length){box.append(el('div','card muted','No radios heard yet.'));return}
  for(const r of s.found){
    const c=el('div','card'+(r.ip===s.ip?' cur':'')), row=el('div','row'), left=el('div');
    const t=el('div','big',r.nickname||r.model||r.ip);
    if(r.ip===s.ip)t.append(el('span','tag','current'));
    left.append(t);
    left.append(el('div','muted',[r.model,r.callsign,r.ip].filter(Boolean).join('  ·  ')));
    let st=r.status.replace('_',' '); if(r.stations)st+=' - '+r.stations.replace(/,/g,', ');
    left.append(el('div','muted',st));
    const b=el('button',null,r.ip===s.ip?'In use':'Use this radio'); b.disabled=r.ip===s.ip; b.onclick=()=>use(r.ip);
    row.append(left,b); c.append(row); box.append(c);
  }
}
let scanned=false;
function showNets(list){
  const box=$('nets');box.textContent='';
  for(const n of list){
    const b=el('button','net'+(n.ssid===$('ssid').value?' sel':''));b.type='button';
    b.append(el('span',null,n.ssid),el('span','muted',(n.rssi>-60?'strong':n.rssi>-75?'good':'weak')+(n.open?', open':'')));
    b.onclick=()=>{$('ssid').value=n.ssid;showNets(list);$('pass').focus()};
    box.append(b);
  }
  $('wmsg').textContent=list.length?'':'No networks found. Tap Find networks to look again.';
  $('wmsg').style.color='';
}
async function scan(fresh){
  $('scan').disabled=true;$('scan').textContent='Searching...';
  let url='/api/scan'+(fresh?'?fresh=1':'');
  for(let i=0;i<20;i++){
    let r; try{r=await (await fetch(url)).json()}catch(e){break}
    if(r.networks.length||!r.scanning)showNets(r.networks);
    if(!r.scanning)break;
    url='/api/scan';
    await new Promise(z=>setTimeout(z,1000));
  }
  $('scan').disabled=false;$('scan').textContent='Find networks';
}
$('scan').onclick=()=>scan(true);
$('showpw').onchange=()=>{$('pass').type=$('showpw').checked?'text':'password'};
function wsay(t,ok){$('wmsg').textContent=t;$('wmsg').style.color=ok?'var(--accent)':''}
let joining=false;
$('wf').onsubmit=async e=>{
  e.preventDefault();
  if(joining)return;
  const ssid=$('ssid').value, btn=$('wf').querySelector('button:not([type])');
  const body='ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent($('pass').value);
  let r; try{r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body})}
  catch(e){wsay('Could not reach the display. Check this phone is still on its Wi-Fi.');return}
  if(!r.ok){wsay(await r.text());return}
  joining=true;btn.disabled=true;btn.textContent='Saved';
  wsay('Saved. Joining '+ssid+'... This phone may drop off the display\'s Wi-Fi for a moment.',true);
  const t0=Date.now();
  while(true){
    await new Promise(z=>setTimeout(z,2000));
    let s=null; try{s=await (await fetch('/api/status')).json()}catch(e){}
    const secs=Math.round((Date.now()-t0)/1000);
    if(s&&s.wifiState==='connected'&&s.display&&s.display!=='0.0.0.0'){
      wsay('Connected to '+ssid+'. On your normal Wi-Fi, the display is at http://'+s.display+'/ (or http://sliceoled.local/). Put this phone back on your normal Wi-Fi and open that address.',true);
      break;
    }
    if(s&&s.wifiError&&secs>=8){wsay('Could not join '+ssid+': '+s.wifiError+' Check it (tick Show password) and save again.');break}
    if(secs>40){wsay('Still trying to join '+ssid+'. Check the password and that it is a 2.4 GHz network, then save again.');break}
    wsay((s?'Joining ':'Waiting for the display... joining ')+ssid+' ('+secs+' s)',true);
  }
  joining=false;btn.disabled=false;btn.textContent='Save and connect';
};
$('wforget').onclick=async()=>{
  if(!confirm('Remove the saved Wi-Fi details? The display will restart.'))return;
  await fetch('/api/wifi/forget',{method:'POST'});
  $('wmsg').textContent='Removed. The display is restarting.';
};
let vfoBusy=false;
$('vfo').onchange=async()=>{
  vfoBusy=true; const on=$('vfo').checked;
  let r; try{r=await fetch('/api/vfo',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'on='+(on?1:0)})}catch(e){}
  $('vmsg').textContent=r&&r.ok?'':(r?await r.text():'Could not reach the display.');
  vfoBusy=false; load();
};
$('f').onsubmit=e=>{e.preventDefault();use($('ip').value)};
$('forget').onclick=()=>post('/api/forget','');
load(); setInterval(load,2000);
</script></body></html>)HTML";

void setupBegin() {
  if (WiFi.status() == WL_CONNECTED) {
    MDNS.end();
    if (MDNS.begin(SETUP_HOSTNAME)) MDNS.addService("http", "tcp", 80);
  }
  if (serverStarted) return;
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", PAGE); });
  server.on("/api/status", HTTP_GET, sendStatus);
  server.on("/api/radio", HTTP_POST, setRadio);
  server.on("/api/forget", HTTP_POST, forgetRadio);
  server.on("/api/vfo", HTTP_POST, setVfo);
  server.on("/api/wifi", HTTP_POST, setWifi);
  server.on("/api/wifi/forget", HTTP_POST, forgetWifi);
  server.on("/api/scan", HTTP_GET, scanWifi);
  server.onNotFound([] {
    // In Wi-Fi setup mode, send every other address (phones' "captive portal"
    // checks included) to the setup page.
    if (apOn && server.hostHeader() != WiFi.softAPIP().toString()) {
      server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/");
      server.send(302, "text/plain", "");
      return;
    }
    server.send(404, "text/plain", "Not found");
  });
  server.begin();
  serverStarted = true;
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("Setup page: http://%s.local/  or  http://%s/\n", SETUP_HOSTNAME, WiFi.localIP().toString().c_str());
}

void setupLoop() {
  if (!reasonLogged) {
    reasonLogged = true;
    if (lastFailReason) Serial.printf("Wi-Fi: join failed, reason %u %s\n", lastFailReason, failText(lastFailReason));
  }
  if (apOn) dns.processNextRequest();
  if (serverStarted) server.handleClient();
  uint32_t now = millis();
  if (pendingConnectMs && (int32_t)(now - pendingConnectMs) >= 0) {
    pendingConnectMs = 0;
    joinRequested = true;                         // the main loop joins and restarts its retry timer
  }
  if (pendingRestartMs && (int32_t)(now - pendingRestartMs) >= 0) ESP.restart();
}
