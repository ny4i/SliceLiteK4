#include "Setup.h"
#include "Flex.h"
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

// ---- Wi-Fi details: saved on the display (web page), else built in (secrets.h) ----
static String wifiSsid, wifiPass, wifiSource;   // wifiSource: saved / firmware / ""
static DNSServer dns;
static bool apOn = false;
static char apName[24] = "";
static uint32_t pendingConnectMs = 0, pendingRestartMs = 0;

static bool unset(const char* s) { return !s || !*s || !strcmp(s, "your-network-name"); }

void setupLoadWifi(const char* fwSsid, const char* fwPass) {
  prefs.begin("sliceoled", true);
  wifiSsid = prefs.getString("wssid", "");
  wifiPass = prefs.getString("wpass", "");
  prefs.end();
  if (wifiSsid.length()) wifiSource = "saved";
  else if (!unset(fwSsid)) { wifiSsid = fwSsid; wifiPass = fwPass ? fwPass : ""; wifiSource = "firmware"; }
  else { wifiSsid = ""; wifiPass = ""; wifiSource = ""; }
}

bool setupHaveWifi() { return wifiSsid.length() > 0; }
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
  WiFi.mode(setupHaveWifi() ? WIFI_AP_STA : WIFI_AP);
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
  if (ip.length())                { flexSetRadio(ip.c_str()); source = "saved"; }
  else if (defaultRadio.length()) { flexSetRadio(defaultRadio.c_str()); source = "default"; }
  else                            { flexSetRadio(""); source = "none"; }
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

static const char* stateText(FlexState s) {
  switch (s) {
    case FLEX_NO_WIFI:  return "No Wi-Fi";
    case FLEX_CHECKING: return "Looking for the radio";
    case FLEX_OFF:      return "Radio off (no reply to ping)";
    case FLEX_NO_API:   return "Radio answers ping, API not ready";
    case FLEX_STANDBY:  return "Connected - standby, no operator";
    case FLEX_RX:       return "Connected - receiving";
    case FLEX_TX:       return "Connected - transmitting";
    case FLEX_NO_RADIO: return "No radio chosen";
  }
  return "";
}

// ---- handlers ----
static void sendStatus() {
  if (flexRadioAutoPicked()) source = "auto";
  String j = "{";
  jsonKV(j, "ip", flexRadioIp());
  jsonKV(j, "source", source.c_str());
  jsonKV(j, "defaultIp", defaultRadio.c_str());
  jsonKV(j, "state", stateText(flex.state));
  jsonKV(j, "model", flex.model);
  jsonKV(j, "nickname", flex.nickname);
  jsonKV(j, "display", WiFi.localIP().toString().c_str());
  jsonKV(j, "wifiSsid", wifiSsid.c_str());
  jsonKV(j, "wifiSource", wifiSource.c_str());
  jsonKV(j, "wifiState", WiFi.status() == WL_CONNECTED ? "connected" : (setupHaveWifi() ? "connecting" : "not set"));
  jsonKV(j, "apName", apOn ? apName : "");
  char num[24];
  snprintf(num, sizeof(num), "%.1f", flex.sDbm);
  j += "\"sDbm\":\""; j += num; j += "\",";
  j += "\"meterAgeMs\":"; j += String((long)(millis() - flex.meterMillis)); j += ',';
  auto num1 = [&](const char* k, float v, const char* fmt) {
    char b[24]; snprintf(b, sizeof(b), fmt, v);
    j += '"'; j += k; j += "\":"; j += isnan(v) ? "null" : b; j += ',';
  };
  num1("supplyV", flex.supplyV, "%.2f");
  num1("paTempC", flex.paTempC, "%.1f");
  num1("paAmps", flex.paAmps, "%.1f");
  num1("fanRpm", flex.fanRpm, "%.0f");
  num1("compDb", flex.compDb, "%.1f");
  j += "\"paStatus\":"; j += String(flex.paStatus); j += ',';
  j += "\"meterPackets\":"; j += String(flexPktCount); j += ',';
  j += "\"meterPacketsBad\":"; j += String(flexPktBad); j += ',';
  j += "\"found\":[";
  int n = flexFoundCount();
  for (int i = 0; i < n; i++) {
    const FlexFound* f = flexFound(i);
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
  flexSetRadio(ip.c_str());
  source = "saved";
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
  if (n == WIFI_SCAN_FAILED) { WiFi.scanNetworks(true); n = WIFI_SCAN_RUNNING; }
  if (n == WIFI_SCAN_RUNNING) { server.send(200, "application/json", "{\"scanning\":true}"); return; }
  String j = "{\"scanning\":false,\"networks\":[";
  int shown = 0;
  for (int i = 0; i < n && shown < 25; i++) {
    String name = WiFi.SSID(i);
    if (!name.length()) continue;
    bool dup = false;
    for (int k = 0; k < i; k++) if (WiFi.SSID(k) == name && WiFi.RSSI(k) >= WiFi.RSSI(i)) { dup = true; break; }
    if (dup) continue;
    if (shown++) j += ',';
    j += "{\"ssid\":"; jsonStr(j, name.c_str());
    j += ",\"rssi\":"; j += String(WiFi.RSSI(i));
    j += ",\"open\":"; j += WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "true" : "false";
    j += '}';
  }
  j += "]}";
  WiFi.scanDelete();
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
.cur{border-color:var(--accent)}#msg,.msg{min-height:1.4em;color:var(--warn);margin-top:6px}
</style></head><body><main>
<h1>SliceOled setup</h1>
<div class="muted">Choose which FlexRadio the display shows.</div>

<div class="card" id="apNote" hidden><b>Wi-Fi setup.</b> Choose your Wi-Fi network below. The display will
join it and this setup network will close after a minute. Then reconnect this phone or computer to your
normal Wi-Fi and open <b>http://sliceoled.local/</b> or the address shown on the display.</div>

<h2>Wi-Fi</h2>
<div class="card"><div class="row">
<div><div class="big" id="wifiName">-</div><div class="muted" id="wifiState"></div></div>
<button class="ghost" id="wforget" title="Remove the Wi-Fi details saved on the display">Forget Wi-Fi</button>
</div>
<form id="wf" style="margin-top:12px">
<div class="row"><input id="ssid" list="nets" placeholder="Wi-Fi network name" autocomplete="off">
<button type="button" class="ghost" id="scan">Find networks</button></div>
<datalist id="nets"></datalist>
<div class="row" style="margin-top:8px"><input id="pass" type="password" placeholder="Wi-Fi password" autocomplete="off">
<button>Save and connect</button></div>
<div class="muted" style="margin-top:6px">2.4 GHz networks only. Saved on the display.</div>
</form><div id="wmsg" class="msg"></div></div>

<h2>Current radio</h2>
<div class="card cur"><div class="row">
<div><div class="big" id="curName">-</div><div class="muted" id="curState"></div></div>
<button class="ghost" id="forget" title="Go back to the built-in default">Forget saved</button>
</div></div>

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
    +({saved:'  ·  saved on this display',firmware:'  ·  built into the firmware'}[s.wifiSource]||'');
  $('wforget').disabled=s.wifiSource!=='saved';
  if(s.apName&&!scanned){scanned=true;scan()}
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
async function scan(){
  $('scan').disabled=true;$('scan').textContent='Searching...';
  for(let i=0;i<15;i++){
    let r; try{r=await (await fetch('/api/scan')).json()}catch(e){break}
    if(!r.scanning){
      const dl=$('nets');dl.textContent='';
      for(const n of r.networks){const o=document.createElement('option');o.value=n.ssid;o.label=n.rssi+' dBm'+(n.open?', open':'');dl.append(o)}
      $('wmsg').textContent=r.networks.length?'':'No networks found.';break}
    await new Promise(z=>setTimeout(z,1000));
  }
  $('scan').disabled=false;$('scan').textContent='Find networks';
}
$('scan').onclick=scan;
$('wf').onsubmit=async e=>{
  e.preventDefault();
  const body='ssid='+encodeURIComponent($('ssid').value)+'&pass='+encodeURIComponent($('pass').value);
  const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body});
  $('wmsg').textContent=r.ok?'Saved. The display is joining '+$('ssid').value+'. Its new address will show on the display.':await r.text();
  $('wmsg').style.color=r.ok?'var(--accent)':'';
};
$('wforget').onclick=async()=>{
  if(!confirm('Remove the saved Wi-Fi details? The display will restart.'))return;
  await fetch('/api/wifi/forget',{method:'POST'});
  $('wmsg').textContent='Removed. The display is restarting.';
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
  if (apOn) dns.processNextRequest();
  if (serverStarted) server.handleClient();
  uint32_t now = millis();
  if (pendingConnectMs && (int32_t)(now - pendingConnectMs) >= 0) {
    pendingConnectMs = 0;
    Serial.printf("Wi-Fi: joining '%s'\n", wifiSsid.c_str());
    WiFi.mode(apOn ? WIFI_AP_STA : WIFI_STA);
    WiFi.disconnect();
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
  }
  if (pendingRestartMs && (int32_t)(now - pendingRestartMs) >= 0) ESP.restart();
}
