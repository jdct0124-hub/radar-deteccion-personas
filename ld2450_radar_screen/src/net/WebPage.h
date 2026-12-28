/*
 * WebPage.h — Pagina de ld2450_radar_web.ino, CONSERVADA: mismo radar en
 * canvas, mismo sondeo de /data cada 100 ms, mismo formato JSON.
 *
 * Anadido (no se ha quitado nada): una tarjeta "Ajustes" que lee y escribe
 * /api/config. Son los MISMOS ajustes que la TFT: cambiar el alcance aqui se
 * ve en la pantalla al instante, y viceversa (llega por max_range en /data).
 */
#ifndef WEB_PAGE_H
#define WEB_PAGE_H

#include <pgmspace.h>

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
  #cfg label{display:flex;justify-content:space-between;align-items:center;padding:3px 0;}
  #cfg select,#cfg button{background:#0e1a16;color:var(--txt);border:1px solid var(--grid);
       border-radius:4px;font:inherit;padding:2px 6px;}
  #cfg button{margin-top:6px;margin-right:6px;cursor:pointer;}
  #cfgmsg{opacity:.7;margin-top:4px;}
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
    <div class="card" id="cfg"><div class="hd">Ajustes (compartidos con la pantalla)</div>
      <label>Alcance <select id="c_range"><option>2</option><option>3</option><option>4</option>
        <option>5</option><option>6</option></select></label>
      <label>Suavizado <select id="c_smooth"><option value="0">OFF</option><option value="1">BAJO</option>
        <option value="2">MEDIO</option><option value="3">ALTO</option></select></label>
      <label>Retencion (ms) <select id="c_hold"></select></label>
      <label>Estelas <input type="checkbox" id="c_trails"></label>
      <label>Etiquetas <input type="checkbox" id="c_labels"></label>
      <label>Espejo X <input type="checkbox" id="c_mirror"></label>
      <button id="b_apply">Aplicar</button><button id="b_save">Guardar</button>
      <div id="cfgmsg"></div>
    </div>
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
  ctx.strokeStyle='#1f3d33';ctx.fillStyle='rgba(39,229,139,.04)';
  ctx.beginPath();ctx.moveTo(CX,CY);
  ctx.arc(CX,CY,R,-Math.PI/2-fovR,-Math.PI/2+fovR);
  ctx.closePath();ctx.fill();ctx.stroke();
  ctx.fillStyle='#3a6e5c';ctx.font='10px monospace';
  const rings=Math.round(MAXR/1000);
  for(let r=1;r<=rings;r++){
    const rr=R*r/rings;
    ctx.strokeStyle='#16302a';
    ctx.beginPath();ctx.arc(CX,CY,rr,-Math.PI/2-fovR,-Math.PI/2+fovR);ctx.stroke();
    ctx.fillText(r+'m',CX+4,CY-rr+12);
  }
  for(let a=-FOV;a<=FOV;a+=30){
    const ar=a*Math.PI/180;
    const ex=CX+Math.sin(ar)*R,ey=CY-Math.cos(ar)*R;
    ctx.strokeStyle='#16302a';
    ctx.beginPath();ctx.moveTo(CX,CY);ctx.lineTo(ex,ey);ctx.stroke();
    ctx.fillText(a+'°',ex-8,ey-4);
  }
  ctx.fillStyle='#27e58b';
  ctx.beginPath();ctx.arc(CX,CY,5,0,2*Math.PI);ctx.fill();
  d.targets.forEach(t=>{
    const px=CX+(t.x/MAXR)*R, py=CY-(t.y/MAXR)*R;
    const col=t.v<-5?'#ff5a5a':(t.v>5?'#27e58b':'#ffd23f');   /* +-5 cm/s = quieto, como la TFT */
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
    const dir=t.v<-5?'acercandose':(t.v>5?'alejandose':'quieto');
    return `<div class="card"><div class="hd">Objetivo ${t.id}</div>
      <div class="row"><span>X (lateral)</span><span>${t.x} mm</span></div>
      <div class="row"><span>Y (frontal)</span><span>${t.y} mm</span></div>
      <div class="row"><span>Distancia</span><span>${t.dist} cm</span></div>
      <div class="row"><span>Angulo</span><span>${t.ang}°</span></div>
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
    document.getElementById('fov').textContent='±'+d.fov+'°';
    document.getElementById('st').textContent=d.radar==='OK'||d.radar===undefined?'EN LINEA':'RADAR '+d.radar;
    lastOk=Date.now();
  }catch(e){
    if(Date.now()-lastOk>1500)document.getElementById('st').textContent='SIN SENAL';
  }
}
draw({max_range:6000,fov:60,targets:[]});
setInterval(poll,100);

/* --- ajustes compartidos con la TFT --- */
const $=id=>document.getElementById(id);
for(let h=0;h<=2000;h+=100){const o=document.createElement('option');o.textContent=h;$('c_hold').appendChild(o);}
function showCfg(c){
  $('c_range').value=c.range_mm/1000;$('c_smooth').value=c.smoothing;$('c_hold').value=c.hold_ms;
  $('c_trails').checked=c.trails;$('c_labels').checked=c.labels;$('c_mirror').checked=c.mirror_x;
  $('cfgmsg').textContent=c.dirty?'Aplicado, sin guardar':'Guardado';
}
let editing=false;   /* no pisar lo que el usuario esta cambiando */
document.querySelectorAll('#cfg select,#cfg input').forEach(e=>e.onchange=()=>{
  editing=true;$('cfgmsg').textContent='Pulsa Aplicar o Guardar';});
async function loadCfg(){if(editing)return;try{showCfg(await (await fetch('/api/config',{cache:'no-store'})).json());}catch(e){}}
async function sendCfg(save){
  const b=new URLSearchParams({range_mm:$('c_range').value*1000,smoothing:$('c_smooth').value,
    hold_ms:$('c_hold').value,trails:+$('c_trails').checked,labels:+$('c_labels').checked,
    mirror_x:+$('c_mirror').checked});
  if(save)b.set('save','1');
  try{const r=await fetch('/api/config',{method:'POST',body:b});editing=false;showCfg(await r.json());}
  catch(e){$('cfgmsg').textContent='Error al enviar';}
}
$('b_apply').onclick=()=>sendCfg(false);$('b_save').onclick=()=>sendCfg(true);
loadCfg();setInterval(loadCfg,3000);
</script></body></html>
)HTML";

#endif  // WEB_PAGE_H
