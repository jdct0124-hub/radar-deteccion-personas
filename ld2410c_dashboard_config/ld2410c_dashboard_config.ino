/*
 * ============================================================
 *  ESP32 + HLK-LD2410C : Dashboard + configuracion via web
 * ============================================================
 *  El LD2410C NO tiene parametro de "tamano de objetivo".
 *  Detecta movimiento y micro-movimiento (respiracion) y reporta
 *  ENERGIA por puerta de distancia. Lo unico que filtra targets
 *  debiles (p.ej. animal pequeno) es el UMBRAL DE SENSIBILIDAD
 *  por puerta -> configurable desde esta web, con el limite de
 *  que subirlo tambien recorta deteccion de personas lejanas.
 *
 *  AP: "LD2410-Sensor" / "00000000"  | Portal: http://192.168.4.1
 *
 *  LD2410C:  VCC->5V  GND->GND
 *            TX->GPIO21 (RX2)   RX->GPIO22 (TX2)  [obligatorio: config]
 *
 *  Comandos (frame: FD FC FB FA | len(2) | cmd(2) | val | 04 03 02 01)
 *    0x00FF habilitar config | 0x00FE salir config | 0x0062 ingenieria
 *    0x0060 rango+tiempo     | 0x0064 sensibilidad  | 0x00A2 fabrica
 *    0x00A3 reiniciar
 *  Valores de comando son [Probable] segun datasheet: verifica si
 *  algo no responde (recuperable con "Restaurar de fabrica").
 * ============================================================
 */

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

// ---------- AP ----------
const char *AP_SSID = "LD2410-Sensor";
const char *AP_PASS = "00000000";
const byte  DNS_PORT = 53;
IPAddress   apIP(192, 168, 4, 1);
DNSServer   dnsServer;
WebServer   server(80);

// ---------- Hardware ----------
constexpr uint8_t  PIN_RADAR_RX = 21;
constexpr uint8_t  PIN_RADAR_TX = 22;
constexpr uint32_t RADAR_BAUD   = 256000;
HardwareSerial RadarSerial(2);

// ---------- Frames fijos ----------
const uint8_t CMD_CFG_ON[]  = {0xFD,0xFC,0xFB,0xFA,0x04,0x00,0xFF,0x00,0x01,0x00,0x04,0x03,0x02,0x01};
const uint8_t CMD_ENG_ON[]  = {0xFD,0xFC,0xFB,0xFA,0x02,0x00,0x62,0x00,0x04,0x03,0x02,0x01};
const uint8_t CMD_CFG_OFF[] = {0xFD,0xFC,0xFB,0xFA,0x02,0x00,0xFE,0x00,0x04,0x03,0x02,0x01};
const uint8_t FRAME_HEAD_CMD[4] = {0xFD,0xFC,0xFB,0xFA};
const uint8_t FRAME_TAIL_CMD[4] = {0x04,0x03,0x02,0x01};

// ---------- Datos ----------
constexpr uint8_t NUM_GATES = 9;
struct LD2410 {
  uint8_t  state = 0;
  uint16_t mDist = 0, sDist = 0, detect = 0;
  uint8_t  mEner = 0, sEner = 0;
  bool     eng = false, hasLight = false;
  uint8_t  gateM[NUM_GATES] = {0}, gateS[NUM_GATES] = {0};
  uint8_t  light = 0, out = 0;
};
LD2410 g;

// ---------- RX state machine ----------
enum RxState { S_SYNC, S_LEN, S_DATA, S_TAIL };
const uint8_t HDR[4]  = {0xF4,0xF3,0xF2,0xF1};
const uint8_t TAIL[4] = {0xF8,0xF7,0xF6,0xF5};
RxState  rxSt = S_SYNC;
uint8_t  hMatch = 0, tMatch = 0, lenIdx = 0, lenBuf[2], data[64];
uint16_t dataLen = 0, dataIdx = 0;

// ---------- Prototipos ----------
void readRadar();
void parseData(const uint8_t *d, uint16_t len);
void sendCmd(const uint8_t *c, size_t n);
void writeFrame(const uint8_t *payload, uint16_t len);
void setRangeTime(uint8_t maxMov, uint8_t maxStat, uint32_t dur);
void setSensitivity(uint16_t gate, uint8_t mov, uint8_t sta);
void factoryReset();
String buildJson();

// ---------- Parser ----------
void parseData(const uint8_t *d, uint16_t len) {
  if (len < 13 || d[1] != 0xAA) return;
  g.state  = d[2];
  g.mDist  = d[3] | (d[4] << 8);
  g.mEner  = d[5];
  g.sDist  = d[6] | (d[7] << 8);
  g.sEner  = d[8];
  g.detect = d[9] | (d[10] << 8);
  g.eng    = (d[0] == 0x01);
  if (g.eng && len >= 33) {
    for (uint8_t i = 0; i < NUM_GATES; i++) g.gateM[i] = d[13 + i];
    for (uint8_t i = 0; i < NUM_GATES; i++) g.gateS[i] = d[22 + i];
    if (len >= 35) { g.light = d[31]; g.out = d[32]; g.hasLight = true; }
    else g.hasLight = false;
  } else g.eng = false;
}

void readRadar() {
  while (RadarSerial.available()) {
    uint8_t b = RadarSerial.read();
    switch (rxSt) {
      case S_SYNC:
        if (b == HDR[hMatch]) { if (++hMatch == 4) { hMatch = 0; lenIdx = 0; rxSt = S_LEN; } }
        else hMatch = (b == HDR[0]) ? 1 : 0;
        break;
      case S_LEN:
        lenBuf[lenIdx++] = b;
        if (lenIdx == 2) { dataLen = lenBuf[0] | (lenBuf[1] << 8); dataIdx = 0;
          rxSt = (dataLen == 0 || dataLen > sizeof(data)) ? S_SYNC : S_DATA; }
        break;
      case S_DATA:
        data[dataIdx++] = b;
        if (dataIdx == dataLen) { tMatch = 0; rxSt = S_TAIL; }
        break;
      case S_TAIL:
        if (b == TAIL[tMatch]) { if (++tMatch == 4) { parseData(data, dataLen); rxSt = S_SYNC; } }
        else { rxSt = S_SYNC; hMatch = (b == HDR[0]) ? 1 : 0; }
        break;
    }
  }
}

// ---------- Envio de comandos ----------
void sendCmd(const uint8_t *c, size_t n) { RadarSerial.write(c, n); RadarSerial.flush(); delay(60); }

void writeFrame(const uint8_t *payload, uint16_t len) {
  uint8_t l[2] = {(uint8_t)(len & 0xFF), (uint8_t)(len >> 8)};
  RadarSerial.write(FRAME_HEAD_CMD, 4);
  RadarSerial.write(l, 2);
  RadarSerial.write(payload, len);
  RadarSerial.write(FRAME_TAIL_CMD, 4);
  RadarSerial.flush();
  delay(60);
}

// Rango maximo (puertas) + tiempo de ausencia (s). Comando 0x0060.
void setRangeTime(uint8_t maxMov, uint8_t maxStat, uint32_t dur) {
  uint8_t p[20]; uint8_t i = 0;
  p[i++] = 0x60; p[i++] = 0x00;
  p[i++] = 0x00; p[i++] = 0x00; p[i++] = maxMov;  p[i++]=0; p[i++]=0; p[i++]=0;
  p[i++] = 0x01; p[i++] = 0x00; p[i++] = maxStat; p[i++]=0; p[i++]=0; p[i++]=0;
  p[i++] = 0x02; p[i++] = 0x00;
  p[i++] = dur & 0xFF; p[i++] = (dur>>8)&0xFF; p[i++] = (dur>>16)&0xFF; p[i++] = (dur>>24)&0xFF;
  sendCmd(CMD_CFG_ON, sizeof(CMD_CFG_ON));
  writeFrame(p, i);
  sendCmd(CMD_ENG_ON, sizeof(CMD_ENG_ON));   // restaurar ingenieria
  sendCmd(CMD_CFG_OFF, sizeof(CMD_CFG_OFF));
}

// Sensibilidad por puerta (0xFFFF = todas). Comando 0x0064.
void setSensitivity(uint16_t gate, uint8_t mov, uint8_t sta) {
  uint8_t p[20]; uint8_t i = 0;
  p[i++] = 0x64; p[i++] = 0x00;
  p[i++] = 0x00; p[i++] = 0x00; p[i++] = gate & 0xFF; p[i++] = (gate>>8)&0xFF; p[i++]=0; p[i++]=0;
  p[i++] = 0x01; p[i++] = 0x00; p[i++] = mov; p[i++]=0; p[i++]=0; p[i++]=0;
  p[i++] = 0x02; p[i++] = 0x00; p[i++] = sta; p[i++]=0; p[i++]=0; p[i++]=0;
  sendCmd(CMD_CFG_ON, sizeof(CMD_CFG_ON));
  writeFrame(p, i);
  sendCmd(CMD_ENG_ON, sizeof(CMD_ENG_ON));
  sendCmd(CMD_CFG_OFF, sizeof(CMD_CFG_OFF));
}

// Restaurar de fabrica (0x00A2) + reiniciar (0x00A3).
void factoryReset() {
  uint8_t reset[2]   = {0xA2, 0x00};
  uint8_t restart[2] = {0xA3, 0x00};
  sendCmd(CMD_CFG_ON, sizeof(CMD_CFG_ON));
  writeFrame(reset, 2);
  writeFrame(restart, 2);
  sendCmd(CMD_CFG_OFF, sizeof(CMD_CFG_OFF));
}

// ---------- JSON ----------
String buildJson() {
  String s = "{\"state\":"; s += g.state;
  s += ",\"mDist\":";  s += g.mDist;  s += ",\"mEner\":"; s += g.mEner;
  s += ",\"sDist\":";  s += g.sDist;  s += ",\"sEner\":"; s += g.sEner;
  s += ",\"detect\":"; s += g.detect; s += ",\"eng\":";   s += (g.eng?"true":"false");
  s += ",\"maxCm\":";  s += (int)(NUM_GATES * 75);
  s += ",\"gateM\":[";
  for (uint8_t i = 0; i < NUM_GATES; i++) { if (i) s += ","; s += g.gateM[i]; }
  s += "],\"gateS\":[";
  for (uint8_t i = 0; i < NUM_GATES; i++) { if (i) s += ","; s += g.gateS[i]; }
  s += "],\"hasLight\":"; s += (g.hasLight?"true":"false");
  s += ",\"light\":"; s += g.light; s += ",\"out\":"; s += g.out; s += "}";
  return s;
}

// ---------- Pagina ----------
const char INDEX_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html><html lang="es"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>LD2410C</title>
<style>
  :root{--bg:#0a0f12;--pan:#10181d;--grid:#1d2a31;--mov:#27e58b;--sta:#4aa3ff;--txt:#d3e3e9;--muted:#6f8893;--dang:#ff5a5a;}
  *{box-sizing:border-box;margin:0;padding:0;}
  body{background:var(--bg);color:var(--txt);font-family:ui-monospace,Menlo,Consolas,monospace;padding:16px;}
  h1{font-size:14px;letter-spacing:2px;color:var(--mov);text-transform:uppercase;margin-bottom:12px;}
  .pill{display:inline-block;padding:10px 18px;border-radius:30px;font-size:16px;font-weight:bold;border:1px solid var(--grid);margin-bottom:16px;}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;}
  .card{background:var(--pan);border:1px solid var(--grid);border-radius:8px;padding:14px;}
  .card h2{font-size:12px;color:var(--muted);text-transform:uppercase;letter-spacing:1px;margin-bottom:10px;}
  .big{font-size:26px;font-weight:bold;} .unit{font-size:13px;color:var(--muted);}
  .bar{height:10px;background:#0b1216;border-radius:6px;overflow:hidden;margin-top:8px;}
  .bar>i{display:block;height:100%;width:0;transition:width .15s;}
  #gauge{position:relative;height:54px;background:var(--pan);border:1px solid var(--grid);border-radius:8px;margin:8px 0 18px;}
  #gauge .tick{position:absolute;top:0;bottom:0;border-left:1px dashed #1d2a31;}
  #gauge .tick span{position:absolute;bottom:-16px;left:-8px;font-size:10px;color:var(--muted);}
  .mk{position:absolute;top:8px;width:14px;height:14px;border-radius:50%;transform:translateX(-50%);border:2px solid #0a0f12;}
  #gates{display:flex;gap:6px;align-items:flex-end;height:150px;margin-top:6px;}
  .gcol{flex:1;display:flex;flex-direction:column;align-items:center;height:100%;}
  .gbars{flex:1;display:flex;gap:3px;align-items:flex-end;width:100%;justify-content:center;}
  .gbars i{width:9px;border-radius:3px 3px 0 0;transition:height .15s;}
  .glab{font-size:9px;color:var(--muted);margin-top:4px;}
  .legend{font-size:11px;color:var(--muted);margin-top:10px;}
  .dot{display:inline-block;width:9px;height:9px;border-radius:50%;margin:0 4px 0 10px;}
  #st{float:right;font-size:11px;color:var(--muted);}
  .cfgrow{display:flex;justify-content:space-between;align-items:center;margin:7px 0;font-size:13px;}
  .cfgrow input,.cfgrow select{background:#0b1216;color:var(--txt);border:1px solid var(--grid);border-radius:5px;padding:5px 8px;width:90px;font-family:inherit;}
  button{background:var(--mov);color:#06120c;border:0;border-radius:6px;padding:9px 14px;font-weight:bold;font-family:inherit;cursor:pointer;margin-top:6px;}
  button.dang{background:var(--dang);color:#1a0606;}
  hr{border:0;border-top:1px solid var(--grid);margin:12px 0;}
  #cfgmsg{font-size:12px;color:var(--mov);margin-top:8px;min-height:16px;}
</style></head><body>
<h1>HLK-LD2410C // Presencia <span id="st">--</span></h1>
<div class="pill" id="pill">--</div>

<div class="card" style="margin-bottom:12px"><h2>Distancia (movil verde / estatico azul / deteccion blanco)</h2>
  <div id="gauge"></div></div>

<div class="grid">
  <div class="card"><h2>Objetivo en movimiento</h2>
    <div class="big" id="md">0<span class="unit"> cm</span></div>
    <div class="unit">energia <span id="me">0</span>/100</div>
    <div class="bar"><i id="meb" style="background:var(--mov)"></i></div></div>
  <div class="card"><h2>Objetivo estatico</h2>
    <div class="big" id="sd">0<span class="unit"> cm</span></div>
    <div class="unit">energia <span id="se">0</span>/100</div>
    <div class="bar"><i id="seb" style="background:var(--sta)"></i></div></div>
  <div class="card"><h2>Distancia de deteccion</h2>
    <div class="big" id="dd">0<span class="unit"> cm</span></div></div>
  <div class="card"><h2>Sensor de luz / OUT</h2>
    <div class="unit">luz <span id="lx">--</span> | OUT <span id="ox">--</span></div></div>
</div>

<div class="card" style="margin-top:12px"><h2>Energia por puerta (ingenieria)</h2>
  <div id="gates"></div>
  <div class="legend"><span class="dot" style="background:var(--mov)"></span>movimiento
    <span class="dot" style="background:var(--sta)"></span>estatico
    &nbsp;|&nbsp;<span id="engnote">esperando...</span></div>
</div>

<div class="card" style="margin-top:12px"><h2>Configuracion</h2>
  <div class="cfgrow"><span>Puerta movil max (1-8)</span><input id="maxMov" type="number" min="1" max="8" value="8"></div>
  <div class="cfgrow"><span>Puerta estatica max (1-8)</span><input id="maxStat" type="number" min="1" max="8" value="8"></div>
  <div class="cfgrow"><span>Tiempo de ausencia (s)</span><input id="dur" type="number" min="0" max="65535" value="5"></div>
  <button onclick="setCfg()">Aplicar rango / tiempo</button>
  <hr>
  <div class="cfgrow"><span>Puerta</span>
    <select id="gsel"><option value="255">Todas</option><option>0</option><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option><option>6</option><option>7</option><option>8</option></select></div>
  <div class="cfgrow"><span>Sensib. movimiento (0-100)</span><input id="movs" type="number" min="0" max="100" value="40"></div>
  <div class="cfgrow"><span>Sensib. estatica (0-100)</span><input id="stas" type="number" min="0" max="100" value="40"></div>
  <button onclick="setSens()">Aplicar sensibilidad</button>
  <p class="legend" style="margin-top:10px">Para reducir disparos por un animal pequeno: sube la sensibilidad (umbral) de las puertas cercanas. Recuerda: tambien recorta personas lejanas.</p>
  <hr>
  <button class="dang" onclick="factory()">Restaurar de fabrica + reiniciar</button>
  <div id="cfgmsg"></div>
</div>

<script>
let lastOk=0,MAXCM=675;
const STATES=[['Sin presencia','#6f8893'],['Movimiento','#27e58b'],['Estatico','#4aa3ff'],['Movimiento + Estatico','#ffd23f']];
const $=id=>document.getElementById(id), v=id=>$(id).value;
function buildGauge(){const gg=$('gauge');gg.innerHTML='';
  for(let m=1;m*100<=MAXCM;m++){const t=document.createElement('div');t.className='tick';
    t.style.left=(m*100/MAXCM*100)+'%';t.innerHTML='<span>'+m+'m</span>';gg.appendChild(t);}
  ['mk_d','mk_s','mk_m'].forEach((id,i)=>{const k=document.createElement('div');k.className='mk';k.id=id;
    k.style.background=['#fff','var(--sta)','var(--mov)'][i];k.style.display='none';gg.appendChild(k);});}
function mark(id,cm){const k=$(id);if(cm>0){k.style.display='block';k.style.left=Math.min(cm/MAXCM*100,100)+'%';}else k.style.display='none';}
function buildGates(){const gt=$('gates');gt.innerHTML='';
  for(let i=0;i<9;i++){const c=document.createElement('div');c.className='gcol';
    c.innerHTML=`<div class="gbars"><i id="gm${i}" style="background:var(--mov)"></i><i id="gs${i}" style="background:var(--sta)"></i></div><div class="glab">${(i*0.75).toFixed(1)}m</div>`;
    gt.appendChild(c);}}
async function poll(){try{
    const d=await (await fetch('/data',{cache:'no-store'})).json();MAXCM=d.maxCm;
    const s=STATES[d.state]||STATES[0];const p=$('pill');p.textContent=s[0];p.style.color=s[1];p.style.borderColor=s[1];
    $('md').innerHTML=d.mDist+'<span class="unit"> cm</span>';$('sd').innerHTML=d.sDist+'<span class="unit"> cm</span>';
    $('dd').innerHTML=d.detect+'<span class="unit"> cm</span>';$('me').textContent=d.mEner;$('se').textContent=d.sEner;
    $('meb').style.width=d.mEner+'%';$('seb').style.width=d.sEner+'%';
    mark('mk_m',d.mDist);mark('mk_s',d.sDist);mark('mk_d',d.detect);
    if(d.eng){for(let i=0;i<9;i++){$('gm'+i).style.height=d.gateM[i]+'%';$('gs'+i).style.height=d.gateS[i]+'%';}$('engnote').textContent='ingenieria activa';}
    else $('engnote').textContent='modo basico (sin puertas)';
    $('lx').textContent=d.hasLight?d.light:'n/d';$('ox').textContent=d.hasLight?d.out:'n/d';
    $('st').textContent='EN LINEA';lastOk=Date.now();
  }catch(e){if(Date.now()-lastOk>1500)$('st').textContent='SIN SENAL';}}
function msg(t){$('cfgmsg').textContent=t;setTimeout(()=>{$('cfgmsg').textContent='';},3000);}
async function setCfg(){msg('aplicando...');msg(await(await fetch(`/setcfg?maxMov=${v('maxMov')}&maxStat=${v('maxStat')}&dur=${v('dur')}`)).text());}
async function setSens(){msg('aplicando...');msg(await(await fetch(`/setsens?gate=${v('gsel')}&mov=${v('movs')}&sta=${v('stas')}`)).text());}
async function factory(){if(!confirm('Restaurar de fabrica y reiniciar el sensor?'))return;msg(await(await fetch('/factory')).text());}
buildGauge();buildGates();setInterval(poll,100);
</script></body></html>
)HTML";

// ---------- Handlers ----------
void handleRoot() { server.send_P(200, "text/html", INDEX_HTML); }
void handleData() { server.sendHeader("Cache-Control", "no-store"); server.send(200, "application/json", buildJson()); }

void setup() {
  Serial.begin(115200);
  delay(300);
  RadarSerial.setRxBufferSize(2048);
  RadarSerial.begin(RADAR_BAUD, SERIAL_8N1, PIN_RADAR_RX, PIN_RADAR_TX);

  sendCmd(CMD_CFG_ON,  sizeof(CMD_CFG_ON));
  sendCmd(CMD_ENG_ON,  sizeof(CMD_ENG_ON));
  sendCmd(CMD_CFG_OFF, sizeof(CMD_CFG_OFF));

  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(AP_SSID, AP_PASS);
  dnsServer.start(DNS_PORT, "*", apIP);
  Serial.printf("AP \"%s\". Portal: http://%s\n", AP_SSID, apIP.toString().c_str());

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.on("/setcfg", []() {
    setRangeTime(server.arg("maxMov").toInt(), server.arg("maxStat").toInt(),
                 (uint32_t)server.arg("dur").toInt());
    server.send(200, "text/plain", "OK: rango/tiempo aplicados");
  });
  server.on("/setsens", []() {
    int gate = server.arg("gate").toInt();
    uint16_t g16 = (gate >= 255) ? 0xFFFF : (uint16_t)gate;
    setSensitivity(g16, server.arg("mov").toInt(), server.arg("sta").toInt());
    server.send(200, "text/plain", "OK: sensibilidad aplicada");
  });
  server.on("/factory", []() {
    server.send(200, "text/plain", "OK: reset enviado, reiniciando sensor...");
    factoryReset();
  });
  server.onNotFound(handleRoot);
  server.begin();
}

void loop() {
  dnsServer.processNextRequest();
  readRadar();
  server.handleClient();
}
