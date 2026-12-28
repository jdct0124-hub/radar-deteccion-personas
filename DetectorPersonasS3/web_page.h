// Pagina web embebida (una sola pagina, sin recursos externos: funciona sin
// Internet). Consulta /api/status cada segundo y envia cambios a /api/config.
#pragma once
#include <pgmspace.h>

static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Detector de personas</title>
<style>
:root{--bg:#0f1318;--card:#171d25;--line:#263040;--tx:#e6edf3;--mut:#8b98a8;--ok:#2fbf71;--bad:#e5484d;--warn:#f0b429;--acc:#3b82f6}
*{box-sizing:border-box}body{margin:0;font:15px/1.45 system-ui,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--tx);padding:16px}
h1{font-size:20px;margin:0 0 4px}.sub{color:var(--mut);font-size:13px;margin-bottom:16px}
.wrap{max-width:980px;margin:0 auto}.grid{display:grid;gap:12px;grid-template-columns:repeat(auto-fit,minmax(220px,1fr))}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px}
.card h2{font-size:12px;letter-spacing:.06em;text-transform:uppercase;color:var(--mut);margin:0 0 10px}
.kv{display:flex;justify-content:space-between;gap:10px;padding:4px 0;border-bottom:1px dashed var(--line);font-size:14px}
.kv:last-child{border:0}.kv b{font-weight:600;font-variant-numeric:tabular-nums;text-align:right;word-break:break-all}
.dot{display:inline-block;width:9px;height:9px;border-radius:50%;margin-right:6px;background:var(--mut)}
.dot.ok{background:var(--ok)}.dot.bad{background:var(--bad)}
#banner{border-radius:12px;padding:22px 16px;text-align:center;font-size:26px;font-weight:700;letter-spacing:.04em;margin-bottom:12px;background:#1d2530;border:1px solid var(--line);transition:background .3s}
#banner.yes{background:#123d2a;border-color:var(--ok);color:#7ff0b0}#banner.no{background:#1d2530}
#banner.off{color:var(--mut)}#banner small{display:block;font-size:14px;font-weight:400;color:var(--mut);margin-top:4px}
.bar{height:10px;background:#0b0e12;border-radius:6px;overflow:hidden;margin-top:8px}.bar i{display:block;height:100%;width:0;background:var(--acc);transition:width .3s}
.bar i.hi{background:var(--ok)}
label{display:block;font-size:13px;color:var(--mut);margin:10px 0 4px}
input[type=text],input[type=number]{width:100%;padding:9px 10px;border-radius:8px;border:1px solid var(--line);background:#0b0e12;color:var(--tx);font-size:14px}
.row{display:flex;gap:10px;align-items:center;flex-wrap:wrap}
button{padding:9px 16px;border-radius:8px;border:0;background:var(--acc);color:#fff;font-weight:600;cursor:pointer;font-size:14px}
button.sec{background:#2a3543}button:disabled{opacity:.5}
.switch{display:flex;align-items:center;gap:8px;margin-top:12px;font-size:14px}
#msg{font-size:13px;margin-top:8px;min-height:18px}#msg.err{color:var(--bad)}#msg.ok{color:var(--ok)}
.imgs{display:flex;gap:12px;flex-wrap:wrap;align-items:flex-start}
.imgs img{background:#000;border-radius:8px;border:1px solid var(--line);max-width:100%}
#frame{width:320px;height:auto}#minp{width:192px;height:192px;image-rendering:pixelated}
.foot{color:var(--mut);font-size:12px;margin-top:14px;text-align:center}
</style></head><body><div class="wrap">
<h1>Detector de personas &middot; ESP32-S3</h1>
<div class="sub">TinyML (TensorFlow Lite Micro, modelo person_detect 96&times;96) sobre un stream HTTP/MJPEG de la red local</div>

<div id="banner" class="off">&mdash;<small id="bsub">esperando datos</small></div>

<div class="grid">
 <div class="card"><h2>Sistema</h2>
  <div class="kv"><span>WiFi</span><b><span id="wdot" class="dot"></span><span id="wifi">-</span></b></div>
  <div class="kv"><span>IP</span><b id="ip">-</b></div>
  <div class="kv"><span>RSSI</span><b id="rssi">-</b></div>
  <div class="kv"><span>Uptime</span><b id="up">-</b></div>
  <div class="kv"><span>Detecci&oacute;n</span><b id="en">-</b></div>
 </div>
 <div class="card"><h2>C&aacute;mara</h2>
  <div class="kv"><span>Estado</span><b><span id="cdot" class="dot"></span><span id="cam">-</span></b></div>
  <div class="kv"><span>Tipo</span><b id="ctype">-</b></div>
  <div class="kv"><span>Resoluci&oacute;n</span><b id="res">-</b></div>
  <div class="kv"><span>Tama&ntilde;o JPEG</span><b id="jsz">-</b></div>
  <div class="kv"><span>Frames OK / fallidos</span><b id="frames">-</b></div>
 </div>
 <div class="card"><h2>Rendimiento</h2>
  <div class="kv"><span>FPS</span><b id="fps">-</b></div>
  <div class="kv"><span>Descarga</span><b id="tf">-</b></div>
  <div class="kv"><span>Decodificaci&oacute;n</span><b id="td">-</b></div>
  <div class="kv"><span>Inferencia</span><b id="ti">-</b></div>
  <div class="kv"><span>Ciclo completo</span><b id="tp">-</b></div>
 </div>
 <div class="card"><h2>Detecci&oacute;n</h2>
  <div class="kv"><span>Confianza persona</span><b id="pct">-</b></div>
  <div class="bar"><i id="pbar"></i></div>
  <div class="kv" style="margin-top:8px"><span>Eventos de detecci&oacute;n</span><b id="det">-</b></div>
  <div class="kv"><span>Frames con persona</span><b id="pf">-</b></div>
  <div class="kv"><span>Inferencias</span><b id="inf">-</b></div>
  <div class="kv"><span>&Uacute;ltima detecci&oacute;n</span><b id="last">-</b></div>
 </div>
 <div class="card"><h2>Memoria</h2>
  <div class="kv"><span>Heap libre</span><b id="heap">-</b></div>
  <div class="kv"><span>Heap m&iacute;nimo</span><b id="heapmin">-</b></div>
  <div class="kv"><span>PSRAM libre</span><b id="psram">-</b></div>
  <div class="kv"><span>Arena TFLM</span><b id="arena">-</b></div>
  <div class="kv"><span>Arena en</span><b id="arenaw">-</b></div>
 </div>
 <div class="card" style="grid-column:1/-1"><h2>Configuraci&oacute;n</h2>
  <form id="cfg" onsubmit="return save(event)">
   <label>URL de la c&aacute;mara (JPEG o MJPEG)</label>
   <input type="text" id="url" placeholder="http://192.168.1.50/capture" required>
   <div class="row">
    <div style="flex:1;min-width:140px"><label>Intervalo entre frames (ms)</label><input type="number" id="interval" min="100" max="60000" step="50" required></div>
    <div style="flex:1;min-width:140px"><label>Umbral de confianza (%)</label><input type="number" id="thr" min="0" max="100" required></div>
   </div>
   <div class="switch"><input type="checkbox" id="enabled"><label for="enabled" style="margin:0">Detecci&oacute;n activada</label></div>
   <div class="row" style="margin-top:12px">
    <button type="submit" id="savebtn">Guardar</button>
    <button type="button" class="sec" onclick="resetCounters()">Reiniciar contadores</button>
    <span class="switch" style="margin:0"><input type="checkbox" id="preview" checked><label for="preview" style="margin:0">Vista previa</label></span>
   </div>
   <div id="msg"></div>
  </form>
 </div>
 <div class="card" style="grid-column:1/-1"><h2>&Uacute;ltimo frame / entrada del modelo (96&times;96)</h2>
  <div class="imgs"><img id="frame" alt="frame" src=""><img id="minp" alt="modelo" src=""></div>
 </div>
</div>
<div class="foot">Actualiza cada segundo &middot; <a style="color:var(--mut)" href="/api/status">/api/status</a></div>
</div>
<script>
const $=id=>document.getElementById(id);let dirty=false,tick=0;
function fmtMs(ms){if(!ms)return'nunca';let s=Math.floor(ms/1000);if(s<60)return'hace '+s+' s';let m=Math.floor(s/60);if(m<60)return'hace '+m+' min';return'hace '+Math.floor(m/60)+' h '+(m%60)+' min'}
function fmtUp(s){let d=Math.floor(s/86400),h=Math.floor(s%86400/3600),m=Math.floor(s%3600/60);return(d?d+'d ':'')+h+'h '+m+'m'}
function kb(b){return(b/1024).toFixed(0)+' KB'}
function fill(d){
 const on=d.settings.enabled;const b=$('banner');
 if(!on){b.className='off';b.firstChild.nodeValue='DETECCIÓN DESACTIVADA';$('bsub').textContent='actívala en la configuración'}
 else if(!d.camera.ok){b.className='off';b.firstChild.nodeValue='SIN CÁMARA';$('bsub').textContent=d.camera.error||''}
 else if(d.detection.person){b.className='yes';b.firstChild.nodeValue='PERSONA DETECTADA';$('bsub').textContent='confianza '+d.detection.personPct+'%'}
 else{b.className='no';b.firstChild.nodeValue='SIN PERSONA';$('bsub').textContent='confianza '+d.detection.personPct+'%'}
 $('wdot').className='dot '+(d.wifi.connected?'ok':'bad');$('wifi').textContent=d.wifi.connected?d.wifi.ssid:'desconectado';
 $('ip').textContent=d.wifi.ip;$('rssi').textContent=d.wifi.rssi+' dBm';$('up').textContent=fmtUp(d.uptime);$('en').textContent=on?'activada':'desactivada';
 $('cdot').className='dot '+(d.camera.ok?'ok':'bad');$('cam').textContent=d.camera.ok?'conectada':(d.camera.error||'error');
 $('ctype').textContent=d.camera.contentType||'-';$('res').textContent=d.camera.width?d.camera.width+'×'+d.camera.height:'-';
 $('jsz').textContent=d.camera.bytes?kb(d.camera.bytes):'-';$('frames').textContent=d.camera.framesOk+' / '+d.camera.framesFailed;
 $('fps').textContent=d.perf.fps.toFixed(2);$('tf').textContent=d.perf.fetchMs+' ms';$('td').textContent=d.perf.decodeMs+' ms';$('ti').textContent=d.perf.inferMs+' ms';$('tp').textContent=d.perf.pipelineMs+' ms';
 $('pct').textContent=d.detection.personPct+' %';const pb=$('pbar');pb.style.width=d.detection.personPct+'%';pb.className=d.detection.personPct>=d.settings.threshold?'hi':'';
 $('det').textContent=d.detection.events;$('pf').textContent=d.detection.personFrames;$('inf').textContent=d.detection.inferences;$('last').textContent=d.detection.lastAgoMs<0?'nunca':fmtMs(d.detection.lastAgoMs);
 $('heap').textContent=kb(d.mem.heapFree);$('heapmin').textContent=kb(d.mem.heapMinFree);$('psram').textContent=(d.mem.psramFree/1024).toFixed(0)+' / '+kb(d.mem.psramTotal);
 $('arena').textContent=kb(d.mem.arenaUsed)+' / '+kb(d.mem.arenaSize);$('arenaw').textContent=d.mem.arenaInPsram?'PSRAM':'RAM interna';
 if(!dirty){$('url').value=d.settings.url;$('interval').value=d.settings.interval;$('thr').value=d.settings.threshold;$('enabled').checked=on}
}
async function poll(){try{const r=await fetch('/api/status',{cache:'no-store'});fill(await r.json())}catch(e){$('bsub').textContent='sin conexión con el ESP32'}
 if($('preview').checked&&(tick++%2==0)){const t=Date.now();$('frame').src='/frame.jpg?t='+t;$('minp').src='/model_input.bmp?t='+t}}
['url','interval','thr','enabled'].forEach(id=>$(id).addEventListener('input',()=>dirty=true));
async function save(ev){ev.preventDefault();const m=$('msg');m.className='';m.textContent='Guardando...';$('savebtn').disabled=true;
 const body=new URLSearchParams({url:$('url').value.trim(),interval:$('interval').value,threshold:$('thr').value,enabled:$('enabled').checked?'1':'0'});
 try{const r=await fetch('/api/config',{method:'POST',body});const j=await r.json();m.className=j.ok?'ok':'err';m.textContent=j.ok?'Guardado':('Error: '+j.error);if(j.ok)dirty=false}
 catch(e){m.className='err';m.textContent='Sin respuesta del ESP32'}$('savebtn').disabled=false;return false}
async function resetCounters(){await fetch('/api/reset',{method:'POST'});$('msg').className='ok';$('msg').textContent='Contadores reiniciados'}
poll();setInterval(poll,1000);
</script></body></html>)HTML";
