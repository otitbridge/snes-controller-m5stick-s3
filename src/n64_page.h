#pragma once
#include <Arduino.h>

static const char kWebPage[] PROGMEM = R"HTML(<!doctype html>
<html lang="ja"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>N64 入力モニター</title>
<style>
body{background:#101823;color:#e6edf5;font:16px system-ui;margin:5vw auto;padding:0 5vw;max-width:760px}
h1{font-size:1.5rem}svg{width:100%;background:#192635;border-radius:16px}
text{fill:#fff;text-anchor:middle;dominant-baseline:central;font:bold 9px system-ui}
.key{fill:#44556a}.down{fill:#137a4b}#axis{fill:#68ddb1}#values{font-variant-numeric:tabular-nums}
</style><h1>N64 入力モニター</h1><p id="status">接続中</p>
<svg viewBox="0 0 240 112" aria-label="ボタンとスティックの位置">
<circle cx="110" cy="80" r="23" fill="none" stroke="#8a99aa"/>
<path d="M87 80h46 M110 57v46" stroke="#526276"/><circle id="axis" visibility="hidden" cx="110" cy="80" r="3"/>
</svg><p><a href="/game" style="color:#8fc5ff">Coin Trailで遊ぶ</a></p><p id="values"></p><p id="pressed"></p><script>
const layout=[['→',52,48],['←',20,48],['↓',36,64],['↑',36,32],
 ['START',108,36],['Z',84,13],['B',168,73],['A',188,89],
 ['C→',219,44],['C←',185,44],['C↓',202,61],['C↑',202,27],['R',204,9],['L',36,9]];
const svg=document.querySelector('svg'), axis=document.querySelector('#axis');
function element(tag,attrs){const e=document.createElementNS(svg.namespaceURI,tag);
 for(const [k,v] of Object.entries(attrs))e.setAttribute(k,v);svg.append(e);return e}
const keys=layout.map(([label,x,y])=>{const width=label==='START'?32:18;
 const key=element('rect',{x:x-width/2,y:y-7,width,height:14,rx:5,class:'key'});
 element('text',{x,y}).textContent=label;return key});
function render(s,status){
 document.querySelector('#status').textContent=status;
 keys.forEach((k,i)=>k.setAttribute('class',s&&(s.mask&(1<<i))?'down':'key'));
 const scale=s?23/Math.max(80,Math.hypot(s.x,s.y)):0;
 axis.setAttribute('visibility',s?'visible':'hidden');
 axis.setAttribute('cx',110+(s?s.x*scale:0));axis.setAttribute('cy',80-(s?s.y*scale:0));
 document.querySelector('#values').textContent=s?'X '+s.x+'　Y '+s.y:'X —　Y —';
 document.querySelector('#pressed').textContent=s?'押下中：'+(layout.filter((_,i)=>s.mask&(1<<i)).map(k=>k[0]).join('、')||'なし'):'';
}
function connect(){let last;const socket=new WebSocket('ws://'+location.hostname+':81/');
 const watchdog=setInterval(()=>{if(Date.now()-last>5000)socket.close()},1000);
 last=Date.now();let seq;
 socket.onmessage=e=>{const s=JSON.parse(e.data);last=Date.now();
 if(seq!==undefined&&((s.seq-seq)>>>0)>=0x80000000)return;
 seq=s.seq;render(s.connected?s:null,s.connected?'コントローラー接続済み':'コントローラー応答なし')};
 socket.onclose=()=>{clearInterval(watchdog);render(null,'Wi-Fi再接続中');setTimeout(connect,1000)};
 socket.onerror=()=>socket.close();
}connect();
</script></html>)HTML";
