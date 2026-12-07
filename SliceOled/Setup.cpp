#include "Setup.h"
#include "Flex.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>

static WebServer server(80);
static Preferences prefs;
static bool serverStarted = false;
static String defaultRadio;
static String source = "none";     // where the current radio came from: saved / default / auto / none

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
.cur{border-color:var(--accent)}#msg{min-height:1.4em;color:var(--warn);margin-top:6px}
</style></head><body><main>
<h1>SliceOled setup</h1>
<div class="muted">Choose which FlexRadio the display shows.</div>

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
$('f').onsubmit=e=>{e.preventDefault();use($('ip').value)};
$('forget').onclick=()=>post('/api/forget','');
load(); setInterval(load,2000);
</script></body></html>)HTML";

void setupBegin() {
  MDNS.end();
  if (MDNS.begin(SETUP_HOSTNAME)) MDNS.addService("http", "tcp", 80);
  if (serverStarted) return;
  server.on("/", HTTP_GET, [] { server.send_P(200, "text/html", PAGE); });
  server.on("/api/status", HTTP_GET, sendStatus);
  server.on("/api/radio", HTTP_POST, setRadio);
  server.on("/api/forget", HTTP_POST, forgetRadio);
  server.onNotFound([] { server.send(404, "text/plain", "Not found"); });
  server.begin();
  serverStarted = true;
  Serial.printf("Setup page: http://%s.local/  or  http://%s/\n", SETUP_HOSTNAME, WiFi.localIP().toString().c_str());
}

void setupLoop() {
  if (serverStarted) server.handleClient();
}
