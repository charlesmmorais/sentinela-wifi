// Sentinela Wi-Fi — painel web (HTML/JS puro, sem CDN: funciona sem internet).
#pragma once
#include <pgmspace.h>

static const char PAGINA_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="pt-BR"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Sentinela Wi-Fi</title>
<style>
:root{--bg:#0d1117;--card:#161b22;--tx:#e6edf3;--mu:#8b949e;--ok:#3fb950;--pr:#d29922;--mv:#f85149;--ca:#58a6ff}
*{box-sizing:border-box}body{margin:0;font:15px system-ui,sans-serif;background:var(--bg);color:var(--tx)}
main{max-width:900px;margin:auto;padding:16px;display:grid;gap:12px}
.card{background:var(--card);border-radius:12px;padding:14px}
#estado{font-size:40px;font-weight:700;letter-spacing:.5px}
#sub{color:var(--mu);margin-top:4px}
.row{display:flex;gap:12px;flex-wrap:wrap}.row .card{flex:1;min-width:140px}
.k{color:var(--mu);font-size:12px;text-transform:uppercase}.v{font-size:24px;font-weight:600}
canvas{width:100%;display:block;border-radius:8px;background:#0b0f14}
button{background:#21262d;color:var(--tx);border:1px solid #30363d;border-radius:8px;padding:8px 14px;cursor:pointer}
h3{margin:0 0 8px;font-size:13px;color:var(--mu);font-weight:500}
</style></head><body><main>
<div class="card"><div id="estado">Conectando…</div><div id="sub"></div></div>
<div class="row">
 <div class="card"><div class="k">Movimento</div><div class="v" id="score">–</div></div>
 <div class="card"><div class="k">Respiração (exp.)</div><div class="v" id="rpm">–</div></div>
 <div class="card"><div class="k">Sinal</div><div class="v" id="rssi">–</div></div>
 <div class="card"><div class="k">Quadros/s</div><div class="v" id="fps">–</div></div>
</div>
<div class="card"><h3>Nota de movimento e limiar (últimos 60 s)</h3><canvas id="g" height="160"></canvas></div>
<div class="card"><h3>Subportadoras ao longo do tempo (desvio da média)</h3><canvas id="w" height="160"></canvas></div>
<div class="card row" style="gap:8px"><button id="rc">Recalibrar (deixe o ambiente vazio por 30 s)</button><button id="ew">Trocar rede Wi-Fi</button></div>
</main><script>
const $=id=>document.getElementById(id);
const COR={aguardando:'--ca',calibrando:'--ca',vazio:'--ok',presenca:'--pr',movimento:'--mv'};
const TXT={aguardando:'Aguardando sinal',calibrando:'Calibrando',vazio:'Ambiente vazio',presenca:'Presença',movimento:'Movimento'};
const hist=[],N=300;let med=null;
const g=$('g'),gx=g.getContext('2d'),w=$('w'),wx=w.getContext('2d');
function ajusta(c){const r=devicePixelRatio||1;c.width=c.clientWidth*r;c.height=160*r}
[g,w].forEach(ajusta);addEventListener('resize',()=>[g,w].forEach(ajusta));
function cor(v){v=Math.max(-1,Math.min(1,v));return v>=0?`rgb(${40+215*v|0},${60+120*v|0},70)`:`rgb(40,${70-40*v|0},${90-160*v|0})`}
function desenhaG(lim){const W=g.width,H=g.height;gx.clearRect(0,0,W,H);
 const top=Math.max(lim*2,...hist.map(h=>h.s),1);
 gx.strokeStyle='#f85149';gx.setLineDash([6,6]);gx.beginPath();const ly=H-lim/top*H;gx.moveTo(0,ly);gx.lineTo(W,ly);gx.stroke();gx.setLineDash([]);
 gx.strokeStyle='#58a6ff';gx.lineWidth=2*(devicePixelRatio||1);gx.beginPath();
 hist.forEach((h,i)=>{const x=i/(N-1)*W,y=H-h.s/top*H;i?gx.lineTo(x,y):gx.moveTo(x,y)});gx.stroke()}
function desenhaW(a){const W=w.width,H=w.height,n=a.length;
 if(!med)med=a.slice();
 const img=wx.getImageData(1,0,W-1,H);wx.putImageData(img,0,0);
 const h=H/n;for(let j=0;j<n;j++){med[j]+=0.02*(a[j]-med[j]);wx.fillStyle=cor((a[j]-med[j])/(0.08*med[j]+1));wx.fillRect(W-2,H-(j+1)*h,2,Math.ceil(h))}}
async function tick(){
 try{const r=await fetch('/api/estado',{cache:'no-store'}),d=await r.json();
  $('estado').textContent=TXT[d.estado]||d.estado;
  $('estado').style.color=getComputedStyle(document.documentElement).getPropertyValue(COR[d.estado]||'--tx');
  $('sub').textContent=d.estado==='calibrando'?`Deixe o ambiente vazio… ${Math.ceil(d.calib)} s`:
   d.estado==='presenca'&&!d.rpm?'Alguém parado no ambiente (aguardando leitura da respiração)':`${d.quadros} quadros de CSI processados na placa`;
  $('score').textContent=`${d.score.toFixed(2)} / ${d.limiar.toFixed(2)}`;
  $('rpm').textContent=d.rpm?`${d.rpm.toFixed(0)} rpm`:'–';
  $('rssi').textContent=`${d.rssi} dBm`;$('fps').textContent=d.fps;
  hist.push({s:d.score});if(hist.length>N)hist.shift();
  desenhaG(d.limiar||1);desenhaW(d.amp)}
 catch(e){$('estado').textContent='Sem conexão com a placa';$('estado').style.color=''}
 setTimeout(tick,200)}
$('rc').onclick=()=>fetch('/api/recalibrar',{method:'POST'});
$('ew').onclick=()=>{if(confirm('Apagar o Wi-Fi salvo? A placa reinicia e abre a rede Sentinela-XXXX para configurar.'))fetch('/api/esquecer-wifi',{method:'POST'})};
tick();
</script></body></html>)HTML";
