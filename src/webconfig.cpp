// =============================================================================
//  webconfig.cpp — SoftAP + WebServer settings portal.
// =============================================================================
#include "webconfig.h"
#include "config.h"
#include "types.h"
#include "storage.h"
#include "ble_tpms.h"
#include "logic.h"
#include "display.h"
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

static const char* AP_SSID = "NX-TPMS-Setup";
static const char* AP_PASS = "tpms1234";          // >= 8 chars for WPA2

static WebServer s_server(80);
static DNSServer s_dns;                            // captive-portal redirector
static bool      s_active = false;                 // AP up (stays up until reboot)
static bool      s_wasPressed = false;
static uint32_t  s_lastBtn = 0;
static uint32_t  s_infoUntil = 0;                  // show AP info screen until this

bool webActive()      { return s_active; }
bool webShowingInfo() { return s_active && (int32_t)(s_infoUntil - millis()) > 0; }

// ---------------------------------------------------------------------------
//  HTML (served once; the page polls /state and posts changes via /set etc.)
// ---------------------------------------------------------------------------
static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html><html><head>
<meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>NX TPMS Setup</title><style>
body{font-family:system-ui,Arial;margin:0;background:#0b0e12;color:#e8ecf2}
h1{font-size:18px;margin:0;padding:14px 16px;background:#161a22}
.card{background:#161a22;margin:12px;padding:14px;border-radius:10px}
.card h2{font-size:14px;margin:0 0 10px;color:#8c94a2}
table{width:100%;border-collapse:collapse}td,th{padding:6px;text-align:left;font-size:14px;border-bottom:1px solid #2a2f3a}
.s-OK{color:#3cc878}.s-Alarm{color:#f04848}.s-Old{color:#ffe020}.s-No{color:#f04848}.s-Not{color:#606a76}
label{display:flex;justify-content:space-between;align-items:center;padding:6px 0;font-size:14px}
input,select{background:#0b0e12;color:#e8ecf2;border:1px solid #2a2f3a;border-radius:6px;padding:6px;font-size:14px}
input[type=number]{width:90px}button{background:#40a0ff;color:#04121f;border:0;border-radius:6px;padding:7px 12px;font-weight:600}
button.r{background:#f04848;color:#fff}.row{display:flex;gap:8px;align-items:center}
small{color:#606a76}</style></head><body>
<h1>NX TPMS — Wi-Fi Setup</h1>

<div class=card><h2>TYRES</h2><table id=tyres></table></div>

<div class=card><h2>NEARBY SENSORS</h2>
<div id=found></div>
<div class=row style=margin-top:8px><button onclick=rescan()>Rescan</button>
<small>Wake a sensor (inflate/deflate) so it appears.</small></div></div>

<div class=card><h2>SWAP / ROTATE TYRES</h2>
<div class=row><select id=swA></select><b>&harr;</b><select id=swB></select>
<button onclick=swap()>Swap</button></div>
<small>Exchanges the sensors (and readings) between two positions.</small></div>

<div class=card><h2>ALARM LIMITS</h2>
<label>Low pressure (PSI)<input type=number id=lowPsi onchange=setv(this)></label>
<label>High pressure (PSI)<input type=number id=highPsi onchange=setv(this)></label>
<label>High temperature (&deg;C)<input type=number id=highTempC onchange=setv(this)></label>
<label>Snooze (min)<input type=number id=snoozeMin onchange=setv(this)></label></div>

<div class=card><h2>UNITS</h2>
<label>Pressure<select id=unitBar onchange=setv(this)><option value=0>PSI</option><option value=1>BAR</option></select></label>
<label>Temperature<select id=unitFahr onchange=setv(this)><option value=0>&deg;C</option><option value=1>&deg;F</option></select></label></div>

<div class=card><h2>DISPLAY</h2>
<label>Brightness (0-255)<input type=number id=brightness onchange=setv(this)></label>
<label>Auto brightness (LDR)<select id=autoBright onchange=setv(this)><option value=0>Off</option><option value=1>On</option></select></label></div>

<div class=card><h2>SIGNAL TIMING</h2>
<label>Old reading after (s)<input type=number id=staleSec onchange=setv(this)></label>
<label>No signal after (s)<input type=number id=deadSec onchange=setv(this)></label></div>

<div class=card><h2>PACKET FORMAT</h2>
<label>Length<input type=number id=pktLen onchange=setv(this)></label>
<label>Pressure index<input type=number id=pIdx onchange=setv(this)></label>
<label>Temp index<input type=number id=tIdx onchange=setv(this)></label>
<label>Temp offset<input type=number id=tempOff onchange=setv(this)></label>
<label>Pressure scale<input type=number step=0.05 id=pScale onchange=setv(this)></label></div>

<script>
const POS=["Front Left","Front Right","Rear Left","Rear Right","Spare"];
const SC={"OK":"#3cc878","Old reading":"#ffe020","Alarm":"#f04848","No signal":"#f04848","Not set":"#606a76"};
let lastFound='';
function setv(el){fetch('/set?'+el.id+'='+encodeURIComponent(el.value));}
function assign(mac,sel){fetch('/assign?pos='+sel.value+'&mac='+encodeURIComponent(mac)).then(refresh);}
function unassign(p){fetch('/unassign?pos='+p).then(refresh);}
function rescan(){fetch('/rescan').then(refresh);}
function swap(){let a=document.getElementById('swA').value,b=document.getElementById('swB').value;
 if(a!==b)fetch('/swap?a='+a+'&b='+b).then(refresh);}
function fillSwap(){let o=POS.map((p,i)=>'<option value='+i+'>'+p+'</option>').join('');
 document.getElementById('swA').innerHTML=o;document.getElementById('swB').innerHTML=o;
 document.getElementById('swB').value=2;}
function put(id,v){let e=document.getElementById(id);if(e&&document.activeElement!==e)e.value=v;}
async function refresh(){
 let s;try{s=await(await fetch('/state')).json();}catch(e){return;}
 let t='<tr><th>Position</th><th>Pressure</th><th>Temp</th><th>Status</th><th>Seen</th><th></th></tr>';
 s.tyres.forEach((y,i)=>{let col=SC[y.status]||'#e8ecf2';
  t+='<tr><td>'+y.pos+'</td><td>'+(y.mac?y.disp:'-')+'</td><td>'+(y.mac?y.tempC+'&deg;C':'-')+
  '</td><td style="color:'+col+'">'+y.status+'</td><td>'+(y.mac?y.age+'s':'-')+
  '</td><td>'+(y.mac?'<button class=r onclick=unassign('+i+')>Remove</button>':'')+'</td></tr>';});
 document.getElementById('tyres').innerHTML=t;
 // assign dropdown lists only FREE positions; skip already-assigned sensors
 let free=s.tyres.map((y,i)=>y.mac?null:i).filter(i=>i!==null);
 let un=s.found.filter(d=>!d.assigned);
 let sig=JSON.stringify(un.map(d=>d.mac))+'|'+JSON.stringify(free);
 let editing=document.activeElement&&document.activeElement.tagName=='SELECT';
 if(!editing && sig!=lastFound){lastFound=sig;
  let f='';
  if(!un.length) f='<small>scanning...</small>';
  else if(!free.length) f='<small>All positions assigned. Remove one first.</small>';
  else un.forEach(d=>{let o=free.map(i=>'<option value='+i+'>'+POS[i]+'</option>').join('');
   f+='<div class=row style="margin:6px 0"><b>'+d.mac+'</b> <small>'+d.psi+'psi '+d.rssi+'dBm</small>'+
   '<select>'+o+'</select><button onclick=assign("'+d.mac+'",this.previousElementSibling)>Assign</button></div>';});
  document.getElementById('found').innerHTML=f;}
 put('lowPsi',s.alarm.lowPsi);put('highPsi',s.alarm.highPsi);put('highTempC',s.alarm.highTempC);
 put('snoozeMin',s.alarm.snoozeMin);put('unitBar',s.units.bar?1:0);put('unitFahr',s.units.fahr?1:0);
 put('brightness',s.disp.brightness);put('autoBright',s.disp.auto?1:0);
 put('staleSec',s.disp.staleSec);put('deadSec',s.disp.deadSec);
 put('pktLen',s.packet.len);put('pIdx',s.packet.pIdx);put('tIdx',s.packet.tIdx);
 put('tempOff',s.packet.tempOff);put('pScale',s.packet.pScale);
}
fillSwap();setInterval(refresh,2000);refresh();
</script></body></html>)HTML";

// ---------------------------------------------------------------------------
//  /state JSON
// ---------------------------------------------------------------------------
static void handleState() {
  uint32_t now = millis();
  String j; j.reserve(1400);
  j += '{';
  j += "\"units\":{\"bar\":" + String(g_settings.unitBar ? 1 : 0) +
       ",\"fahr\":" + String(g_settings.unitFahr ? 1 : 0) + "},";
  j += "\"alarm\":{\"lowPsi\":" + String(g_alarm.lowPsi, 0) +
       ",\"highPsi\":" + String(g_alarm.highPsi, 0) +
       ",\"highTempC\":" + String(g_alarm.highTempC) +
       ",\"snoozeMin\":" + String(g_alarm.snoozeMin) + "},";
  j += "\"disp\":{\"brightness\":" + String(g_settings.brightness) +
       ",\"auto\":" + String(g_settings.autoBrightness ? 1 : 0) +
       ",\"staleSec\":" + String(g_settings.staleSec) +
       ",\"deadSec\":" + String(g_settings.deadSec) + "},";
  j += "\"packet\":{\"len\":" + String(g_fmt.length) +
       ",\"pIdx\":" + String(g_fmt.pIdx) + ",\"tIdx\":" + String(g_fmt.tIdx) +
       ",\"tempOff\":" + String(g_fmt.tempOffset) +
       ",\"pScale\":" + String(g_fmt.pScale, 2) + "},";

  // tyres
  bleLock();
  SensorConfig sc[POS_COUNT]; TyreReading rd[POS_COUNT];
  memcpy(sc, g_sensors, sizeof(sc));
  memcpy(rd, g_readings, sizeof(rd));
  bleUnlock();

  j += "\"tyres\":[";
  for (int p = 0; p < POS_COUNT; ++p) {
    uint8_t st = deriveStatus(sc[p], rd[p], g_alarm, g_settings, now);
    char disp[16];
    if (g_settings.unitBar) snprintf(disp, sizeof(disp), "%.2f bar", psiToBar(rd[p].pressurePsi));
    else                    snprintf(disp, sizeof(disp), "%d psi", (int)lround(rd[p].pressurePsi));
    if (p) j += ',';
    j += "{\"pos\":\""; j += posName(p);
    j += "\",\"mac\":\""; j += sc[p].mac;
    j += "\",\"disp\":\""; j += disp;
    j += "\",\"tempC\":" + String(rd[p].tempC);
    j += ",\"age\":" + String(rd[p].everSeen ? (now - rd[p].lastSeenMs) / 1000UL : 0UL);
    j += ",\"status\":\""; j += statusText(st); j += "\"}";
  }
  j += "],";

  // discovered
  DiscoveredSensor found[MAX_DISCOVERED];
  int n = bleGetDiscovered(found, 12000);
  j += "\"found\":[";
  for (int i = 0; i < n; ++i) {
    bool assigned = false;
    for (int p = 0; p < POS_COUNT; ++p)
      if (sc[p].mac[0] && macEqual(sc[p].mac, found[i].mac)) { assigned = true; break; }
    if (i) j += ',';
    j += "{\"mac\":\""; j += found[i].mac;
    j += "\",\"psi\":" + String((int)lround(found[i].pressurePsi));
    j += ",\"rssi\":" + String(found[i].rssi);
    j += ",\"assigned\":" + String(assigned ? 1 : 0) + "}";
  }
  j += "]}";

  s_server.send(200, "application/json", j);
}

// ---------------------------------------------------------------------------
//  /set?key=value  (applies one field, persists the relevant group)
// ---------------------------------------------------------------------------
static void handleSet() {
  bool okAlarm = false, okSettings = false, okPacket = false;
  auto has = [&](const char* k){ return s_server.hasArg(k); };
  auto fv  = [&](const char* k){ return s_server.arg(k).toFloat(); };
  auto iv  = [&](const char* k){ return s_server.arg(k).toInt(); };

  if (has("lowPsi"))   { g_alarm.lowPsi   = fv("lowPsi");   okAlarm = true; }
  if (has("highPsi"))  { g_alarm.highPsi  = fv("highPsi");  okAlarm = true; }
  if (has("highTempC")){ g_alarm.highTempC= iv("highTempC");okAlarm = true; }
  if (has("snoozeMin")){ g_alarm.snoozeMin= iv("snoozeMin");okAlarm = true; }

  if (has("unitBar"))   { g_settings.unitBar = iv("unitBar"); okSettings = true; }
  if (has("unitFahr"))  { g_settings.unitFahr= iv("unitFahr");okSettings = true; }
  if (has("brightness")){ g_settings.brightness = constrain(iv("brightness"),0,255);
                          displaySetBrightness(g_settings.brightness); okSettings = true; }
  if (has("autoBright")){ g_settings.autoBrightness = iv("autoBright"); okSettings = true; }
  if (has("staleSec"))  { g_settings.staleSec = iv("staleSec"); okSettings = true; }
  if (has("deadSec"))   { g_settings.deadSec  = iv("deadSec");  okSettings = true; }

  if (has("pktLen")) { bleLock(); g_fmt.length = constrain(iv("pktLen"),8,31); bleUnlock(); okPacket = true; }
  if (has("pIdx"))   { bleLock(); g_fmt.pIdx = iv("pIdx"); bleUnlock(); okPacket = true; }
  if (has("tIdx"))   { bleLock(); g_fmt.tIdx = iv("tIdx"); bleUnlock(); okPacket = true; }
  if (has("tempOff")){ bleLock(); g_fmt.tempOffset = iv("tempOff"); bleUnlock(); okPacket = true; }
  if (has("pScale")) { bleLock(); g_fmt.pScale = fv("pScale"); bleUnlock(); okPacket = true; }

  if (okAlarm)    storageSaveAlarm();
  if (okSettings) storageSaveSettings();
  if (okPacket)   storageSavePacket();
  s_server.send(200, "text/plain", "ok");
}

static void handleAssign() {
  int pos = s_server.arg("pos").toInt();
  String mac = s_server.arg("mac");
  if (pos >= 0 && pos < POS_COUNT && mac.length() >= 11) {
    bleLock();
    strncpy(g_sensors[pos].mac, mac.c_str(), sizeof(g_sensors[pos].mac));
    g_sensors[pos].mac[sizeof(g_sensors[pos].mac)-1] = '\0';
    normaliseMac(g_sensors[pos].mac);
    g_sensors[pos].enabled = true;
    g_readings[pos] = TyreReading();
    bleUnlock();
    storageSaveSensors();
    bleRemoveDiscovered(g_sensors[pos].mac);   // drop from scan list at once
  }
  s_server.send(200, "text/plain", "ok");
}

static void handleUnassign() {
  int pos = s_server.arg("pos").toInt();
  if (pos >= 0 && pos < POS_COUNT) {
    bleLock();
    g_sensors[pos].mac[0] = '\0';
    g_readings[pos] = TyreReading();
    bleUnlock();
    storageSaveSensors();
  }
  s_server.send(200, "text/plain", "ok");
}

static void handleSwap() {
  int a = s_server.arg("a").toInt();
  int b = s_server.arg("b").toInt();
  if (a >= 0 && a < POS_COUNT && b >= 0 && b < POS_COUNT && a != b) {
    bleLock();
    SensorConfig sc = g_sensors[a]; g_sensors[a] = g_sensors[b]; g_sensors[b] = sc;
    TyreReading  rd = g_readings[a]; g_readings[a] = g_readings[b]; g_readings[b] = rd;
    bleUnlock();
    storageSaveSensors();
  }
  s_server.send(200, "text/plain", "ok");
}

static void handleRescan() { bleClearDiscovered(); s_server.send(200, "text/plain", "ok"); }
static void handleRoot()   { s_server.send_P(200, "text/html", INDEX_HTML); }

// Captive-portal: any unknown host/path (OS connectivity checks) -> redirect
// to the portal so the phone/laptop pops it up automatically on connect.
static void handleCaptive() {
  s_server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
  s_server.send(302, "text/plain", "");
}

// ---------------------------------------------------------------------------
//  AP info screen (shown on the TFT while the portal is active)
// ---------------------------------------------------------------------------
static void drawApScreen() {
  IPAddress ip = WiFi.softAPIP();
  tft.fillScreen(Theme::BG);
  tft.fillRect(0, 0, SCREEN_W, 26, Theme::ACCENT);
  tft.setTextColor(Theme::BG); tft.setFont(&fonts::Font2); tft.setTextSize(1);
  tft.setTextDatum(textdatum_t::middle_center);
  tft.drawString("Wi-Fi Setup Mode", SCREEN_W/2, 13);

  tft.setTextColor(Theme::TXT);
  tft.setTextDatum(textdatum_t::top_left);
  tft.drawString("Connect to Wi-Fi:", 14, 44);
  tft.setTextColor(Theme::ACCENT);
  tft.drawString((String("  ") + AP_SSID).c_str(), 14, 66);
  tft.setTextColor(Theme::TXT_DIM);
  tft.drawString((String("  password: ") + AP_PASS).c_str(), 14, 88);
  tft.setTextColor(Theme::TXT);
  tft.drawString("Then open in a browser:", 14, 120);
  tft.setTextColor(Theme::GREEN);
  tft.drawString((String("  http://") + ip.toString()).c_str(), 14, 142);
  tft.setTextColor(Theme::TXT_DIM); tft.setFont(&fonts::Font0);
  tft.drawString("All settings + sensor pairing are on the page.", 14, 176);
  tft.drawString("Press BOOT again to exit setup mode.", 14, 194);
}

// ---------------------------------------------------------------------------
//  Start / stop
// ---------------------------------------------------------------------------
static void startAP() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  delay(150);
  IPAddress ip = WiFi.softAPIP();

  // DNS catch-all so every lookup resolves to us (captive portal).
  s_dns.setErrorReplyCode(DNSReplyCode::NoError);
  s_dns.start(53, "*", ip);

  s_server.on("/",        handleRoot);
  s_server.on("/state",   handleState);
  s_server.on("/set",     handleSet);
  s_server.on("/assign",  handleAssign);
  s_server.on("/unassign",handleUnassign);
  s_server.on("/swap",    handleSwap);
  s_server.on("/rescan",  handleRescan);
  // Common OS connectivity-check URLs -> bounce to the portal.
  s_server.on("/generate_204", handleCaptive);   // Android
  s_server.on("/gen_204",      handleCaptive);
  s_server.on("/hotspot-detect.html", handleCaptive); // iOS/macOS
  s_server.on("/ncsi.txt",     handleCaptive);   // Windows
  s_server.onNotFound(handleCaptive);
  s_server.begin();

  s_active = true;
  s_infoUntil = millis() + 6000;     // show info screen briefly, then dashboard
  Serial.printf("[NX-TPMS] AP up: SSID=%s  http://%s\n", AP_SSID, ip.toString().c_str());
  drawApScreen();
}

void webBegin() {
  pinMode(PIN_BOOT, INPUT_PULLUP);
}

void webTick() {
  // BOOT button: first press starts the AP (stays up until reboot). Pressing it
  // again just re-shows the connection-info screen for a few seconds.
  bool pressed = (digitalRead(PIN_BOOT) == LOW);
  if (pressed && !s_wasPressed && (millis() - s_lastBtn) > 400) {
    s_lastBtn = millis();
    if (!s_active) {
      startAP();
    } else {
      s_infoUntil = millis() + 6000;
      drawApScreen();
    }
  }
  s_wasPressed = pressed;

  if (s_active) {
    s_dns.processNextRequest();
    s_server.handleClient();
  }
}
