// Dashboard page stored in flash (PROGMEM).
// No external libraries or CDN: works on a WiFi network without Internet access.
// Polls /api/data every 2 s and loads /api/history on open.
// Warning thresholds come from the firmware (TEMP_BAD_C, MQ135_BAD_RAW, DUST_BAD_UGM3).
#pragma once
#include <Arduino.h>

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Environment monitor</title>
<style>
:root{--bg:#f3f5f7;--card:#fff;--fg:#17202a;--mut:#64707d;--line:#e2e6ea;
--ok:#1e9e5a;--warn:#d98a00;--bad:#d64036;--alert:#d64036;--acc:#2f6fd6;--accbg:rgba(47,111,214,.12)}
@media (prefers-color-scheme:dark){:root{--bg:#0f1418;--card:#182027;--fg:#e8edf1;
--mut:#93a0ab;--line:#2a343d;--ok:#3ccf7e;--warn:#f2b230;--bad:#ff6b5e;--alert:#b3332a;--acc:#6aa1ff;--accbg:rgba(106,161,255,.16)}}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
.wrap{max-width:960px;margin:0 auto;padding:16px}
header{display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:8px;margin:4px 0 16px}
h1{font-size:20px;margin:0}
.sub{color:var(--mut);font-size:13px}
.pill{display:inline-flex;align-items:center;gap:6px;padding:4px 10px;border-radius:99px;font-size:13px;background:var(--card);border:1px solid var(--line)}
.dot{width:8px;height:8px;border-radius:50%;background:var(--mut)}
.ok .dot{background:var(--ok)}.warn .dot{background:var(--warn)}.bad .dot{background:var(--bad)}
.grid{display:grid;grid-template-columns:repeat(4,1fr);gap:12px}
@media (max-width:720px){.grid{grid-template-columns:repeat(2,1fr)}}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px}
.m{border-top:4px solid var(--line);cursor:pointer}
.m.l0{border-top-color:var(--ok)}.m.l1{border-top-color:var(--warn)}.m.l2{border-top-color:var(--bad)}
.m.sel{outline:2px solid var(--acc);outline-offset:-1px}
.lbl{color:var(--mut);font-size:13px}
.val{font-size:32px;font-weight:650;font-variant-numeric:tabular-nums;margin:4px 0 2px;white-space:nowrap}
.val small{font-size:14px;font-weight:500;color:var(--mut);margin-left:4px}
.tag{font-size:12px;font-weight:600}
.l0 .tag{color:var(--ok)}.l1 .tag{color:var(--warn)}.l2 .tag{color:var(--bad)}
.chart{margin-top:12px}
.alert{display:flex;align-items:center;gap:8px;margin:0 0 12px;padding:10px 14px;border-radius:12px;
background:var(--alert);color:#fff;font-weight:600}
.alert[hidden]{display:none}
.ch{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:8px;margin-bottom:8px}
.tabs{display:flex;flex-wrap:wrap;gap:4px}
.tabs button{border:1px solid var(--line);background:transparent;color:var(--fg);border-radius:8px;padding:5px 10px;font:inherit;font-size:13px;cursor:pointer}
.tabs button.on{background:var(--accbg);border-color:var(--acc);color:var(--acc)}
canvas{width:100%;height:240px;display:block;touch-action:none}
.info{margin-top:12px;display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:10px 16px}
.info b{display:block;font-weight:600;font-variant-numeric:tabular-nums}
footer{color:var(--mut);font-size:12px;margin-top:14px;text-align:center}
</style>
</head>
<body>
<div class="wrap">
<header>
  <div><h1>Environmental monitoring station</h1><div class="sub" id="upd">Loading…</div></div>
  <span class="pill" id="st"><span class="dot"></span><span id="stt">Connecting</span></span>
</header>

<div class="alert" id="warn" hidden>⚠ Warning: poor air quality, the red LED on the board is on</div>
<div class="grid" id="cards"></div>

<div class="card chart">
  <div class="ch"><b id="cht">Chart</b><div class="tabs" id="tabs"></div></div>
  <canvas id="cv"></canvas>
</div>

<div class="card info">
  <div><span class="lbl">MQTT broker</span><b id="i_mqtt">--</b></div>
  <div><span class="lbl">WiFi</span><b id="i_rssi">--</b></div>
  <div><span class="lbl">IP address</span><b id="i_ip">--</b></div>
  <div><span class="lbl">Uptime</span><b id="i_up">--</b></div>
  <div><span class="lbl">Frames OK / CRC errors</span><b id="i_fr">--</b></div>
  <div><span class="lbl">Sensor node</span><b id="i_node">--</b></div>
  <div><span class="lbl">Node to FPGA link errors</span><b id="i_le">--</b></div>
  <div><span class="lbl">Sensor health</span><b id="i_sh">--</b></div>
</div>
<footer>STM32 → FPGA Tang Nano 9K → ESP32 · updates every 2 s</footer>
</div>

<script>
// Defaults match the firmware; replaced by d.lim from the ESP32
let LIM={temp:40,mq135:2000,dust:150};
const S=[
 {k:'temp',n:'Temperature',u:'°C',d:1,f:2,th:()=>[LIM.temp],lv:v=>v>LIM.temp?[2,'Too hot']:[0,'Normal']},
 {k:'hum',n:'Humidity',u:'%RH',d:1,f:2,th:()=>[],lv:v=>v<30?[1,'Dry']:v>80?[1,'Humid']:[0,'Comfortable']},
 {k:'mq135',n:'Gas MQ135',u:'ADC',d:0,f:4,th:()=>[LIM.mq135],lv:v=>v>LIM.mq135?[2,'Poor']:[0,'Good']},
 {k:'dust',n:'Dust',u:'µg/m³',d:1,f:16,th:()=>[LIM.dust],lv:v=>v>LIM.dust?[2,'Poor']:[0,'Good']}];
// Sensor status bits from the STM32 (see uart_fpga.h)
const ST={DHT_STALE:1,DHT_LOST:2,MQ_FAULT:4,MQ_WARMUP:8,DUST_FAULT:16};
const MAXN=180,$=id=>document.getElementById(id);
let H=[],lastSeq=-1,sel=0,lastOk=0,lastAge=null,hover=null,status=0;

// --- cards ---
$('cards').innerHTML=S.map((s,i)=>`<div class="card m" id="c${i}" data-i="${i}">
<div class="lbl">${s.n}</div><div class="val"><span id="v${i}">--</span><small>${s.u}</small></div>
<div class="tag" id="t${i}">Waiting for data</div></div>`).join('');
$('tabs').innerHTML=S.map((s,i)=>`<button data-i="${i}">${s.n}</button>`).join('');
document.querySelectorAll('[data-i]').forEach(e=>e.onclick=()=>pick(+e.dataset.i));
function pick(i){sel=i;hover=null;
 document.querySelectorAll('.tabs button').forEach((b,j)=>b.classList.toggle('on',j==i));
 document.querySelectorAll('.m').forEach((c,j)=>c.classList.toggle('sel',j==i));
 $('cht').textContent=S[i].n+' ('+S[i].u+')';draw();}

function fmt(v,d){return v==null||isNaN(v)?'--':Number(v).toFixed(d)}
function showVals(x){S.forEach((s,i)=>{const v=x[s.k];if(v==null)return;
 let [l,t]=s.lv(v);
 if(status&s.f){l=1;t='Sensor fault';}
 else if(s.k=='mq135'&&status&ST.MQ_WARMUP){l=1;t='Warming up';}
 $('v'+i).textContent=fmt(v,s.d);$('t'+i).textContent=t;
 $('c'+i).className='card m l'+l+(i==sel?' sel':'');});}
function dur(sec){const d=Math.floor(sec/86400),h=Math.floor(sec%86400/3600),m=Math.floor(sec%3600/60);
 return d?d+' d '+h+' h':h?h+' h '+m+' min':m?m+' min '+(sec%60)+' s':sec+' s';}
function setSt(c,t){$('st').className='pill '+c;$('stt').textContent=t;}

// --- data ---
async function get(u){const c=new AbortController(),t=setTimeout(()=>c.abort(),4000);
 try{const r=await fetch(u,{cache:'no-store',signal:c.signal});if(!r.ok)throw 0;return await r.json();}
 finally{clearTimeout(t);}}
async function loadHistory(){try{const j=await get('/api/history'),now=Date.now();
 H=j.s.map(a=>({t:now-a[0],temp:a[1],hum:a[2],mq135:a[3],dust:a[4]}));
 if(H.length)showVals(H[H.length-1]);draw();}catch(e){}}
async function poll(){
 try{const d=await get('/api/data');lastOk=Date.now();
  if(d.lim)LIM=d.lim;
  if(d.status!=null)status=d.status;
  $('warn').hidden=!d.warning;
  if(d.seq<lastSeq){lastSeq=d.seq;await loadHistory();}
  if(d.age!=null&&d.seq!==lastSeq){
   const x={t:Date.now()-d.age,temp:d.temp,hum:d.hum,mq135:d.mq135,dust:d.dust};
   if(lastSeq>=0||!H.length){H.push(x);if(H.length>MAXN)H.shift();}
   lastSeq=d.seq;showVals(x);draw();}
  lastSeq=d.seq;lastAge=d.age==null?null:d.age;
  $('i_mqtt').textContent=d.mqtt?'Connected':'Disconnected';
  $('i_mqtt').style.color=d.mqtt?'var(--ok)':'var(--bad)';
  $('i_rssi').textContent=d.rssi+' dBm ('+(d.rssi>-60?'strong':d.rssi>-75?'fair':'weak')+')';
  $('i_ip').textContent=d.ip;$('i_up').textContent=dur(d.uptime);
  $('i_fr').textContent=d.seq+' / '+d.bad;
  $('i_node').textContent=d.node=='timeout'?'Offline':'Online';
  $('i_node').style.color=d.node=='timeout'?'var(--bad)':'var(--ok)';
  $('i_le').textContent=d.link_err;
  const f=[];
  if(status&ST.DHT_LOST)f.push('DHT11 lost');else if(status&ST.DHT_STALE)f.push('DHT11 retry');
  if(status&ST.MQ_FAULT)f.push('MQ135 fault');else if(status&ST.MQ_WARMUP)f.push('MQ135 warm-up');
  if(status&ST.DUST_FAULT)f.push('dust sensor fault');
  $('i_sh').textContent=f.length?f.join(', '):'All sensors OK';
  $('i_sh').style.color=status&(ST.DHT_LOST|ST.MQ_FAULT|ST.DUST_FAULT)?'var(--bad)':'var(--ok)';
  if(d.age==null)setSt('warn','No data from the FPGA yet');
  else if(d.age>(d.timeout||5000))setSt('warn','No new data from the FPGA');
  else if(d.node=='timeout')setSt('bad','Sensor node offline');
  else setSt('ok','Live');
 }catch(e){setSt('bad','ESP32 unreachable');$('warn').hidden=true;}
 updText();}
function updText(){
 if(!lastOk){$('upd').textContent='Loading…';return;}
 if(lastAge==null){$('upd').textContent='No data yet';return;}
 const s=Math.round((lastAge+Date.now()-lastOk)/1000);
 $('upd').textContent='Updated '+(s<2?'just now':s+' s ago');}

// --- chart ---
const cv=$('cv'),cx=cv.getContext('2d');
function css(n){return getComputedStyle(document.documentElement).getPropertyValue(n).trim();}
function draw(){
 const dpr=window.devicePixelRatio||1,W=cv.clientWidth,Hh=cv.clientHeight;
 if(cv.width!=W*dpr||cv.height!=Hh*dpr){cv.width=W*dpr;cv.height=Hh*dpr;}
 cx.setTransform(dpr,0,0,dpr,0,0);cx.clearRect(0,0,W,Hh);
 const s=S[sel],mut=css('--mut'),line=css('--line'),acc=css('--acc');
 cx.font='12px system-ui,sans-serif';cx.fillStyle=mut;
 if(H.length<2){cx.textAlign='center';cx.fillText('Waiting for more samples…',W/2,Hh/2);return;}
 const L=44,R=10,T=10,B=24,pw=W-L-R,ph=Hh-T-B;
 const now=Date.now(),t0=Math.min(H[0].t,now-60000),span=now-t0;
 let lo=Infinity,hi=-Infinity;H.forEach(p=>{lo=Math.min(lo,p[s.k]);hi=Math.max(hi,p[s.k]);});
 let pad=(hi-lo)*0.1||Math.max(1,Math.abs(hi)*0.05);lo-=pad;hi+=pad;
 if(s.k!='temp'&&lo<0)lo=0;
 // Round the Y axis to 1/2/5 x 10^n steps
 const r=(hi-lo)/4,e=Math.pow(10,Math.floor(Math.log10(r))),f=r/e,
  st=(f<=1?1:f<=2?2:f<=5?5:10)*e;lo=Math.floor(lo/st)*st;hi=Math.ceil(hi/st)*st;
 const nT=Math.round((hi-lo)/st),dp=st<1?1:0;
 const X=t=>L+(t-t0)/span*pw,Y=v=>T+(hi-v)/(hi-lo)*ph;
 // Grid and Y labels
 cx.strokeStyle=line;cx.lineWidth=1;cx.textAlign='right';cx.textBaseline='middle';
 for(let i=0;i<=nT;i++){const v=lo+st*i,y=Y(v);
  cx.beginPath();cx.moveTo(L,y);cx.lineTo(W-R,y);cx.stroke();
  cx.fillText(fmt(v,dp),L-6,y);}
 // X labels
 cx.textAlign='left';cx.textBaseline='alphabetic';
 cx.fillText(Math.round(span/60000)+' min ago',L,Hh-6);
 cx.textAlign='right';cx.fillText('now',W-R,Hh-6);
 // Warning threshold
 cx.setLineDash([4,4]);
 s.th().forEach(v=>{if(v<lo||v>hi)return;const y=Y(v);
  cx.strokeStyle=css('--bad');
  cx.beginPath();cx.moveTo(L,y);cx.lineTo(W-R,y);cx.stroke();});
 cx.setLineDash([]);
 // Area and line
 cx.beginPath();H.forEach((p,i)=>{const x=X(p.t),y=Y(p[s.k]);i?cx.lineTo(x,y):cx.moveTo(x,y);});
 cx.strokeStyle=acc;cx.lineWidth=2;cx.lineJoin='round';cx.stroke();
 cx.lineTo(X(H[H.length-1].t),T+ph);cx.lineTo(X(H[0].t),T+ph);cx.closePath();
 cx.fillStyle=css('--accbg');cx.fill();
 // Hovered sample
 const p=hover!=null?H[hover]:H[H.length-1];
 if(p){const x=X(p.t),y=Y(p[s.k]);
  if(hover!=null){cx.strokeStyle=mut;cx.lineWidth=1;cx.beginPath();cx.moveTo(x,T);cx.lineTo(x,T+ph);cx.stroke();}
  cx.fillStyle=acc;cx.beginPath();cx.arc(x,y,4,0,7);cx.fill();
  if(hover!=null){const ago=Math.round((now-p.t)/1000),txt=fmt(p[s.k],s.d)+' '+s.u+' · '+ago+' s ago';
   cx.font='600 12px system-ui,sans-serif';const tw=cx.measureText(txt).width+12;
   let bx=Math.min(Math.max(x-tw/2,L),W-R-tw);
   cx.fillStyle=css('--card');cx.strokeStyle=line;cx.fillRect(bx,T,tw,20);cx.strokeRect(bx,T,tw,20);
   cx.fillStyle=css('--fg');cx.textAlign='left';cx.textBaseline='middle';cx.fillText(txt,bx+6,T+10);}}
 cv._X=X;}
function near(e){if(!cv._X||H.length<2)return;const r=cv.getBoundingClientRect(),mx=e.clientX-r.left;
 let b=0,bd=1e9;H.forEach((p,i)=>{const d=Math.abs(cv._X(p.t)-mx);if(d<bd){bd=d;b=i;}});hover=b;draw();}
cv.addEventListener('pointermove',near);cv.addEventListener('pointerdown',near);
cv.addEventListener('pointerleave',()=>{hover=null;draw();});
window.addEventListener('resize',draw);

pick(0);
loadHistory().then(poll);
setInterval(poll,2000);
setInterval(()=>{updText();if(hover==null)draw();},1000);
</script>
</body>
</html>)rawliteral";
