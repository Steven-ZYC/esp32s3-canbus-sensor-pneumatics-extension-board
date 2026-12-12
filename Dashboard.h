#pragma once
#include <Arduino.h>
const char DASHBOARD[] PROGMEM = R"PAGE(<!doctype html>
<html lang="zh-CN"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>扩展板控制台</title><style>
*{box-sizing:border-box}body{margin:0 auto;max-width:1000px;padding:16px;background:#eef3f2;color:#16342e;font:16px system-ui,sans-serif}header,.row{display:flex;align-items:center;gap:8px;flex-wrap:wrap}header{justify-content:space-between}
h1{font-size:1.65rem}h2{font-size:1.15rem;margin:0 0 12px}section{background:white;border-radius:10px;padding:16px;margin:12px 0}button,input,select{font:inherit;padding:7px;border:1px solid #a2b5af;border-radius:5px;background:white}button{cursor:pointer}button:disabled{opacity:.5}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(202px,1fr));gap:8px;margin-top:12px}.card{border:1px solid #cedad7;border-radius:7px;padding:10px}.card strong{display:block;margin-bottom:6px}.on{color:#007955}input{max-width:100%}pre{background:#112e2a;color:#ecf8f3;padding:12px;overflow:auto;max-height:16em;font-size:.84rem}#off{background:#8a342a;color:white}#msg{color:#8a342a}
.card.active{background:#e1edff;border-color:#548ad0;color:#134184}
</style><header><h1>扩展板控制台</h1><span id="link">正在连接…</span></header>
<section><h2>气动输出</h2><div class="row"><button id="off">全部断电</button><label>脉冲时长 <input id="ms" type="number" min="1" value="250" style="width:6em"> ms</label></div><div class="grid" id="valves"></div></section>
<section><h2>光电门</h2><div class="grid" id="gates"></div></section>
<section><h2>CAN 总线</h2><p id="canState"></p><form class="row" id="frame"><select id="format" aria-label="帧格式"><option value="std">标准帧</option><option value="ext">扩展帧</option></select><label>ID <input id="cid" size="8" placeholder="十六进制" required pattern="[0-9A-Fa-f]{1,8}"></label><label>数据 <input id="data" size="23" placeholder="如 01 A2 FF"></label><button>发送帧</button></form><pre id="frames"></pre></section>
<section><h2>阀与光电门记录</h2><pre id="events"></pre></section><output id="msg" role="status"></output>
<script>
const el=id=>document.getElementById(id);
let online=false;
function connection(ok){online=ok;el('link').textContent=ok?'● 已连接':'离线 · 数据已过期';document.querySelectorAll('button').forEach(b=>b.disabled=!ok)}
async function command(path,args){
 if(!online)return;
 try{const r=await fetch('/api/'+path,{method:'POST',headers:{'X-Board-Control':'1'},body:new URLSearchParams(args),signal:AbortSignal.timeout(4000)});
 if(!r.ok)throw Error(await r.text());el('msg').textContent=path==='can'?'发送请求已入队':'阀指令已执行'}
 catch(e){el('msg').textContent='指令状态请核对：'+e.message}
}
el('off').onclick=()=>command('valve',{action:'allOff'});
for(let i=1;i<=12;i++){
 const card=document.createElement('div');card.className='card';card.innerHTML='<strong></strong>';el('valves').append(card);
 for(const [action,title] of [['on','通电'],['off','断电'],['pulse','脉冲']]){
 const b=document.createElement('button');b.textContent=title;card.append(b);
 b.onclick=()=>{if(action==='pulse'&&!el('ms').reportValidity())return;command('valve',{channel:i,action,ms:el('ms').value})}}
}
for(let i=0;i<4;i++){const c=document.createElement('div');c.className='card';el('gates').append(c)}
el('frame').onsubmit=e=>{e.preventDefault();const data=el('data').value.replace(/\s/g,'');
 if(!/^(?:[a-fA-F0-9]{2}){0,8}$/.test(data)){el('msg').textContent='请输入 0 至 8 个完整的十六进制字节';return}
 command('can',{format:el('format').value,id:el('cid').value,data})};
function renderGates(s){
 Array.from(el('gates').children).forEach((card,i)=>{
   const active=Boolean(s.gates & (1<<i));
   const level=(s.levels & (1<<i))?'HIGH':'LOW';
   card.classList.toggle('active', active);
   card.textContent='光电门 '+(i+1)+' · '+(active?'触发':'空闲')+' · '+level+' ｜ 累计 '+s.gateCounts[i]+' 次';
 });
}
function renderBoard(s){
 el('ms').max=s.maxPulse;el('valves').querySelectorAll('strong').forEach((v,i)=>{const on=(s.valves>>i)&1;v.textContent='阀 '+(i+1)+' · '+(on?'已通电':'已断电');v.className=on?'on':''});
 el('canState').textContent=s.can+' ｜ 接收 '+s.rx+' ｜ 漏收 '+s.missed+' ｜ 发送失败 '+s.txFailed+' ｜ 总线错误 '+s.errors;
 for(const k of ['frames','events'])el(k).textContent=s[k].join('\n')||'暂无记录';
}
let nextFull=0;
async function poll(){
 const full=performance.now()>=nextFull;
 const controller=new AbortController();
 const timer=setTimeout(()=>controller.abort(),2500);
 try{
   const r=await fetch(full?'/api/status':'/api/gates',{cache:'no-store',signal:controller.signal});
   if(!r.ok)throw Error();
   const s=await r.json();
   renderGates(s);
   if(full){renderBoard(s);nextFull=performance.now()+500}
   if(!online)connection(true);
 }catch{
   connection(false);
   nextFull=0;
   for(const card of el('gates').children){card.classList.remove('active');card.textContent='等待读取'}
 }finally{
   clearTimeout(timer);
   setTimeout(poll,online?50:500);
 }
}
connection(false);poll();
</script></html>)PAGE";
