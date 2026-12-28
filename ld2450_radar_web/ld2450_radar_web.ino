/*
 * ============================================================
 *  ESP32 + HLK-LD2450 : Radar web sobre Access Point
 * ============================================================
 *  - El ESP32 levanta un AP (SSID "LD2450-Radar", pass 00000000)
 *  - Sirve UNA pagina HTML; el navegador dibuja el radar.
 *  - El ESP32 solo entrega datos crudos en /data (JSON).
 *
 *  Conectar a la red y abrir:  http://192.168.4.1
 *
 *  Reparto de trabajo (clave para no perder frames):
 *    ESP32  -> parsea UART + sirve JSON (ligero)
 *    Navegador -> renderiza el grafico (canvas)
 *
 *  Conexion LD2450:
 *    VCC -> 5V | GND -> GND
 *    TX  -> GPIO21 (RX2)   [MIDE el nivel: si idle=5V usa divisor]
 *    RX  -> GPIO22 (TX2)   [opcional, solo para configurar]
 *
 *  Protocolo: AA FF 03 00 | 3x(Xi16,Yi16,Vi16,distU16) | 55 CC
 *             30 bytes, little-endian, 256000 8N1, bit15=signo.
 * ============================================================
 */

#include <Arduino.h>
#include <math.h>
#include <WiFi.h>
#include <WebServer.h>

// ---------- Access Point ----------
const char *AP_SSID = "LD2450-Radar";
const char *AP_PASS = "00000000";        // WPA2: minimo 8 caracteres
WebServer server(80);

// ---------- Hardware radar ----------
constexpr uint8_t  PIN_RADAR_RX = 21;     // ESP32 RX2 <- LD2450 TX
constexpr uint8_t  PIN_RADAR_TX = 22;     // ESP32 TX2 -> LD2450 RX
constexpr uint32_t RADAR_BAUD   = 256000;
HardwareSerial RadarSerial(2);

// ---------- Protocolo ----------
constexpr uint8_t  FRAME_HEAD[4] = {0xAA, 0xFF, 0x03, 0x00};
constexpr uint8_t  FRAME_TAIL[2] = {0x55, 0xCC};
constexpr size_t   FRAME_LEN     = 30;
constexpr uint8_t  MAX_TARGETS   = 3;

// ---------- Parametros de visualizacion ----------
constexpr int  MAX_RANGE_MM = 6000;       // alcance maximo a mostrar
constexpr int  FOV_DEG      = 60;          // campo de vision +/- grados

// ---------- Objetivo ----------
struct Target {
  int16_t  x, y, speed;
  uint16_t distRes;
  bool     active;
};
Target targets[MAX_TARGETS];

// ---------- Recepcion ----------
uint8_t rxBuf[FRAME_LEN];
size_t  rxIndex   = 0;
uint8_t matchHead = 0;

// ---------- Prototipos ----------
void readRadar();
void parseFrame(const uint8_t *p);
int16_t  decodeSigned(uint8_t l, uint8_t h);
uint16_t decodeUnsigned(uint8_t l, uint8_t h);
String   buildJson();
void handleRoot();
void handleData();

// ---------- Decodificacion ----------
int16_t decodeSigned(uint8_t l, uint8_t h) {
  uint16_t raw = (uint16_t)l | ((uint16_t)h << 8);
  return (raw & 0x8000) ? (int16_t)(raw & 0x7FFF) : -(int16_t)(raw & 0x7FFF);
}
uint16_t decodeUnsigned(uint8_t l, uint8_t h) {
  return (uint16_t)l | ((uint16_t)h << 8);
}

// ---------- Parser ----------
void parseFrame(const uint8_t *p) {
  for (uint8_t i = 0; i < MAX_TARGETS; i++) {
    const uint8_t *t = p + i * 8;
    targets[i].x       = decodeSigned(t[0], t[1]);
    targets[i].y       = decodeSigned(t[2], t[3]);
    targets[i].speed   = decodeSigned(t[4], t[5]);
    targets[i].distRes = decodeUnsigned(t[6], t[7]);
    targets[i].active  = !(targets[i].x == 0 && targets[i].y == 0 &&
                           targets[i].speed == 0 && targets[i].distRes == 0);
  }
}

void readRadar() {
  while (RadarSerial.available()) {
    uint8_t b = RadarSerial.read();
    if (rxIndex == 0) {
      if (b == FRAME_HEAD[matchHead]) {
        rxBuf[matchHead] = b; matchHead++;
        if (matchHead == 4) { rxIndex = 4; matchHead = 0; }
      } else {
        matchHead = (b == FRAME_HEAD[0]) ? 1 : 0;
        if (matchHead == 1) rxBuf[0] = b;
      }
      continue;
    }
    rxBuf[rxIndex++] = b;
    if (rxIndex == FRAME_LEN) {
      if (rxBuf[28] == FRAME_TAIL[0] && rxBuf[29] == FRAME_TAIL[1])
        parseFrame(&rxBuf[4]);
      rxIndex = 0; matchHead = 0;
    }
  }
}

// ---------- JSON para /data ----------
String buildJson() {
  String s = "{\"max_range\":";
  s += MAX_RANGE_MM;
  s += ",\"fov\":";
  s += FOV_DEG;
  s += ",\"targets\":[";
  bool first = true;
  for (uint8_t i = 0; i < MAX_TARGETS; i++) {
    if (!targets[i].active) continue;
    if (!first) s += ",";
    first = false;
    float dist = sqrtf((float)targets[i].x * targets[i].x +
                       (float)targets[i].y * targets[i].y) / 10.0f; // cm
    float ang  = atan2f((float)targets[i].x, (float)targets[i].y) * 180.0f / PI;
    s += "{\"id\":"; s += (i + 1);
    s += ",\"x\":";  s += targets[i].x;
    s += ",\"y\":";  s += targets[i].y;
    s += ",\"v\":";  s += targets[i].speed;
    s += ",\"dist\":"; s += String(dist, 1);
    s += ",\"ang\":";  s += String(ang, 1);
    s += "}";
  }
  s += "]}";
  return s;
}

// ---------- Pagina (renderiza en el navegador) ----------
const char INDEX_HTML[] PROGMEM = R"HTML(
<!DOCTYPE html><html lang="es"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>LD2450 Radar</title>
<style>
  :root{--bg:#0a0f0d;--grid:#1f3d33;--accent:#27e58b;--txt:#cfe9df;}
  *{box-sizing:border-box;margin:0;padding:0;}
  body{background:var(--bg);color:var(--txt);font-family:ui-monospace,Menlo,Consolas,monospace;
       display:flex;flex-wrap:wrap;gap:16px;padding:16px;justify-content:center;}
  h1{width:100%;font-size:15px;letter-spacing:2px;color:var(--accent);text-transform:uppercase;}
  #wrap{display:flex;flex-wrap:wrap;gap:16px;align-items:flex-start;justify-content:center;}
  canvas{background:radial-gradient(circle at 50% 100%,#0e1a16,#070b0a);
         border:1px solid var(--grid);border-radius:8px;max-width:100%;height:auto;}
  #panel{min-width:240px;flex:1;max-width:340px;}
  .stat{display:flex;justify-content:space-between;border-bottom:1px dashed var(--grid);
        padding:6px 0;font-size:13px;}
  .stat b{color:var(--accent);}
  .card{border:1px solid var(--grid);border-radius:6px;padding:8px 10px;margin-top:8px;font-size:12px;}
  .card .hd{color:var(--accent);font-weight:bold;margin-bottom:4px;}
  .row{display:flex;justify-content:space-between;}
  .empty{opacity:.5;font-size:12px;margin-top:8px;}
</style></head><body>
<h1>HLK-LD2450 // Seguimiento en tiempo real</h1>
<div id="wrap">
  <canvas id="radar" width="640" height="420"></canvas>
  <div id="panel">
    <div class="stat"><span>Estado</span><b id="st">--</b></div>
    <div class="stat"><span>Objetivos activos</span><b id="cnt">0</b></div>
    <div class="stat"><span>Alcance</span><b id="rng">--</b></div>
    <div class="stat"><span>FOV</span><b id="fov">--</b></div>
    <div id="cards"></div>
  </div>
</div>
<script>
const cv=document.getElementById('radar'),ctx=cv.getContext('2d');
const W=cv.width,H=cv.height,CX=W/2,CY=H-18,R=350;
let MAXR=6000,FOV=60,frames=0,lastOk=0;

function draw(d){
  MAXR=d.max_range;FOV=d.fov;
  ctx.clearRect(0,0,W,H);
  const fovR=FOV*Math.PI/180;
  // sector FOV
  ctx.strokeStyle='#1f3d33';ctx.fillStyle='rgba(39,229,139,.04)';
  ctx.beginPath();ctx.moveTo(CX,CY);
  ctx.arc(CX,CY,R,-Math.PI/2-fovR,-Math.PI/2+fovR);
  ctx.closePath();ctx.fill();ctx.stroke();
  // arcos de rango (cada 1 m)
  ctx.fillStyle='#3a6e5c';ctx.font='10px monospace';
  const rings=Math.round(MAXR/1000);
  for(let r=1;r<=rings;r++){
    const rr=R*r/rings;
    ctx.strokeStyle='#16302a';
    ctx.beginPath();ctx.arc(CX,CY,rr,-Math.PI/2-fovR,-Math.PI/2+fovR);ctx.stroke();
    ctx.fillText(r+'m',CX+4,CY-rr+12);
  }
  // lineas de angulo
  for(let a=-FOV;a<=FOV;a+=30){
    const ar=a*Math.PI/180;
    const ex=CX+Math.sin(ar)*R,ey=CY-Math.cos(ar)*R;
    ctx.strokeStyle='#16302a';
    ctx.beginPath();ctx.moveTo(CX,CY);ctx.lineTo(ex,ey);ctx.stroke();
    ctx.fillText(a+'\u00B0',ex-8,ey-4);
  }
  // sensor
  ctx.fillStyle='#27e58b';
  ctx.beginPath();ctx.arc(CX,CY,5,0,2*Math.PI);ctx.fill();
  // objetivos
  d.targets.forEach(t=>{
    const px=CX+(t.x/MAXR)*R, py=CY-(t.y/MAXR)*R;
    // color por movimiento: v<0 acercando(rojo), v>0 alejando(verde), 0 quieto(amarillo)
    const col=t.v<0?'#ff5a5a':(t.v>0?'#27e58b':'#ffd23f');
    ctx.fillStyle=col;
    ctx.beginPath();ctx.arc(px,py,7,0,2*Math.PI);ctx.fill();
    ctx.strokeStyle=col;ctx.globalAlpha=.3;
    ctx.beginPath();ctx.arc(px,py,13,0,2*Math.PI);ctx.stroke();ctx.globalAlpha=1;
    ctx.fillStyle='#cfe9df';ctx.font='11px monospace';
    ctx.fillText('T'+t.id+' '+t.dist+'cm',px+10,py);
  });
}

function cards(ts){
  const c=document.getElementById('cards');
  if(!ts.length){c.innerHTML='<div class="empty">Sin objetivos en rango.</div>';return;}
  c.innerHTML=ts.map(t=>{
    const dir=t.v<0?'acercandose':(t.v>0?'alejandose':'quieto');
    return `<div class="card"><div class="hd">Objetivo ${t.id}</div>
      <div class="row"><span>X (lateral)</span><span>${t.x} mm</span></div>
      <div class="row"><span>Y (frontal)</span><span>${t.y} mm</span></div>
      <div class="row"><span>Distancia</span><span>${t.dist} cm</span></div>
      <div class="row"><span>Angulo</span><span>${t.ang}\u00B0</span></div>
      <div class="row"><span>Velocidad</span><span>${t.v} cm/s (${dir})</span></div>
    </div>`;}).join('');
}

async function poll(){
  try{
    const r=await fetch('/data',{cache:'no-store'});
    const d=await r.json();
    draw(d);cards(d.targets);
    document.getElementById('cnt').textContent=d.targets.length;
    document.getElementById('rng').textContent=(d.max_range/1000)+' m';
    document.getElementById('fov').textContent='\u00B1'+d.fov+'\u00B0';
    document.getElementById('st').textContent='EN LINEA';
    lastOk=Date.now();
  }catch(e){
    if(Date.now()-lastOk>1500)document.getElementById('st').textContent='SIN SENAL';
  }
}
draw({max_range:6000,fov:60,targets:[]});
setInterval(poll,100);
</script></body></html>
)HTML";

// ---------- Handlers ----------
void handleRoot() { server.send_P(200, "text/html", INDEX_HTML); }
void handleData() {
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", buildJson());
}

void setup() {
  Serial.begin(115200);
  delay(300);

  // Buffer RX grande: evita perder frames mientras se sirve HTTP
  RadarSerial.setRxBufferSize(2048);
  RadarSerial.begin(RADAR_BAUD, SERIAL_8N1, PIN_RADAR_RX, PIN_RADAR_TX);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.printf("AP \"%s\" listo. Abre http://%s\n",
                AP_SSID, WiFi.softAPIP().toString().c_str());

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.begin();
}

void loop() {
  readRadar();             // drena UART (rapido, sin bloqueo)
  server.handleClient();   // atiende HTTP
}
