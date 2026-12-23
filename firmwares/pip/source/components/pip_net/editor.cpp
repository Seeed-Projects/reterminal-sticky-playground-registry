// The phone page (plan §3.13): on the home network, at http://pip.local or
// Pip's address, an editor for notes and lists, the weather's place and the
// time zone, voice notes, books for the Reader, backup and restore, and
// firmware upload. A PIN from Pip's screen
// opens a session; every API call then carries its token in an X-Pip-Token
// header. Uploaded firmware isn't signed yet (a release requirement, §3.15):
// the PIN on Pip's own screen is what stands between the LAN and a flash.
// A custom header can't be sent cross-site without a preflight, which this
// server never answers, so other web pages can't make edits. Notes aren't
// secrets (no Wi-Fi password or key passes through here), so plain HTTP on the
// home network is acceptable for them.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "internal.h"
#include "mdns.h"
#include "pip/net/net.h"
#include "pip/net/wire.h"
#include "pip/update/update.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
constexpr int kMaxBadPins = 5;
constexpr size_t kMaxEditBody = 12 * 1024;
constexpr int64_t kSessionIdleUs = 30 * 60 * 1000000LL;
constexpr uint32_t kPlaceWaitMs = 25000;  // a place search plus a weather fetch
constexpr size_t kMaxBackupBody = 512 * 1024;
constexpr size_t kMinFirmware = 64 * 1024;
constexpr size_t kMaxDrain = 8 * 1024 * 1024;  // read a refused image to its end, so the page sees why
constexpr int kRecvWaits = 6;                   // receive timeouts in a row before giving up (~30 s)
constexpr size_t kMaxBook = 100 * 1024 * 1024;  // the page says so too
constexpr size_t kPictureBytes = 96016;         // a .p2b: pip/gfx/picture.h

SemaphoreHandle_t s_lock = nullptr;
httpd_handle_t s_server = nullptr;
PageHooks s_hooks;
char s_pin[8] = "";
int s_bad_pins = 0;
bool s_pin_reset = false;
char s_token[33] = "";  // empty: no session
int64_t s_token_used_us = 0;
volatile int64_t s_last_use_us = 0;
bool s_mdns = false;

struct Lock {
    Lock() { xSemaphoreTake(s_lock, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(s_lock); }
};

constexpr char kPage[] = R"PAGE(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Pip</title><style>
body{font-family:system-ui,sans-serif;max-width:40em;margin:0 auto;padding:1em;line-height:1.4}
h1{font-size:1.4em;margin:.2em 0}section{border:2px solid #000;border-radius:12px;padding:.6em .8em;margin:1em 0}
input,textarea,button{font:inherit}input[type=text],textarea{width:100%;box-sizing:border-box;padding:.35em}
.row{display:flex;gap:.5em;align-items:center;margin:.3em 0}.row input[type=text]{flex:1}
.done input[type=text]{text-decoration:line-through;color:#555}.title{font-weight:bold}
button{padding:.35em .8em}input[type=checkbox]{width:1.4em;height:1.4em}#msg{min-height:1.4em}
small{display:block;margin-top:.4em}select{font:inherit;padding:.3em}.grow{flex:1;min-width:0;overflow-wrap:anywhere}
</style></head><body><h1>Pip</h1><p id="msg"></p>
<form id="login" hidden><label>PIN on Pip's screen <input id="pin" inputmode="numeric" maxlength="6" autocomplete="off"></label> <button>Open</button></form>
<div id="main" hidden><section><b>Weather place:</b> <span id="place">not set</span>
<div class="row"><input id="query" type="text" placeholder="Town or postal code" maxlength="60"><select id="units"><option value="c">&deg;C</option><option value="f">&deg;F</option></select><button id="setplace">Save</button></div>
<small>Weather data by <a href="https://open-meteo.com/">Open-Meteo.com</a> (CC BY 4.0)</small></section>
<section><b>Time zone:</b> <span id="zone">not set</span>
<div class="row"><button id="setzone">Use this phone's time zone</button></div><small id="phonezone"></small></section>
<section><b>Your birthday:</b> <span id="bday">not set</span>
<div class="row"><select id="bdmonth"><option value="0">Month</option></select><select id="bdday"><option value="0">Day</option></select><button id="setbday">Save</button><button id="clearbday">Clear</button></div>
<small>Pip wears a party hat around it. The date stays on Pip and in its backups.</small></section>
<section><b>Voice notes</b><div id="voice"></div><small>They stay on Pip's microSD card. When Pip is online it sends them to your transcription bridge, and their text shows here.</small></section>
<section><b>Books</b><div id="books"></div>
<div class="row"><input id="bookfile" type="file" accept=".epub,.txt,application/epub+zip,text/plain" multiple><button id="sendbook">Send to Pip</button></div>
<small>EPUB or plain-text books without DRM, up to 100 MB each, for the Reader in Pip's Tools. They go into <code>pip/books</code> on Pip's microSD card.</small></section>
<section><b>Pictures</b><div id="pics"></div>
<div class="row"><label>While Pip sleeps <select id="sleepshow"><option value="pip">snoozing Pip</option><option value="picture">the chosen picture</option><option value="both">the picture with a small Pip</option><option value="book">the cover of the book I'm reading</option></select></label></div>
<div class="row"><input id="picfile" type="file" accept="image/*"></div>
<div id="conv" hidden><div class="row"><select id="picshape"><option value="p">Upright, 480 × 800</option><option value="l">Sideways, 800 × 480</option></select><label><input id="picfit" type="checkbox"> Whole picture</label></div>
<canvas id="picview" style="display:block;width:100%;max-width:24em;touch-action:none;border:1px solid #000"></canvas>
<div class="row">Zoom <input id="piczoom" type="range" min="100" max="400" value="100" class="grow"></div>
<div class="row">Light <input id="piclight" type="range" min="-80" max="80" value="0" class="grow"> Contrast <input id="piccon" type="range" min="-50" max="100" value="0" class="grow"></div>
<div class="row"><input id="picname" type="text" maxlength="48" placeholder="Name"><button id="sendpic">Send to Pip</button></div></div>
<small>Choose a photo, drag it to place it, and send it. The preview is what Pip shows: four grays.</small></section>
<section><b>Wi-Fi captures</b><div id="caps"></div>
<small>PCAP files Pip saved from the Listen view, in <code>pip/capture</code> on the microSD card. Download them to open in Wireshark. They hold nearby Wi-Fi traffic, so keep them to yourself.</small></section>
<section><b>Backup</b><div class="row"><button id="backup">Download a backup</button></div>
<div class="row"><input id="restorefile" type="file" accept=".json,application/json"><button id="restore">Restore</button></div>
<small>A backup holds Pip's memories, the Journal, the notes and lists, Sudoku, the life counter, your reading places and bookmarks, and the settings, never the Wi-Fi password, keys or voice notes. Restoring replaces those, then Pip restarts.</small></section>
<section><b>Firmware:</b> <span id="fw"></span>
<div class="row"><input id="fwfile" type="file" accept=".bin"><button id="install">Install</button></div>
<small>A <code>pip_firmware.bin</code> from a build. If it doesn't start properly, Pip goes back to the firmware it runs now.</small></section>
<h2>Notes and lists</h2><div class="row"><button id="newlist">New list</button><button id="newnote">New note</button><button id="refresh">Refresh</button></div><div id="entries"></div></div>
<script>
let token=sessionStorage.getItem('pip')||'',seq=-1;
const $=id=>document.getElementById(id),msg=t=>{$('msg').textContent=t||''};
function el(tag,props,...kids){const e=document.createElement(tag);Object.assign(e,props||{});e.append(...kids);return e}
function show(){$('login').hidden=!!token;$('main').hidden=!token}
function signedOut(){token='';sessionStorage.removeItem('pip');show()}
async function call(path,body,raw){
 const r=await fetch(path,{method:body===undefined?'GET':'POST',headers:{'X-Pip-Token':token,'Content-Type':'application/json'},body:body===undefined?undefined:raw?body:JSON.stringify(body)});
 if(r.status==401){signedOut();throw new Error('Enter the PIN from Pip\'s screen again.')}
 const j=await r.json().catch(()=>({error:'Pip sent something unreadable.'}));
 if(!r.ok)throw new Error(j.error||'Pip refused that.');return j}
async function edit(e){try{msg('Saving…');render(await call('/api/edit',e));msg('Saved.')}catch(x){msg(x.message)}}
function render(book){seq=book.seq;const box=$('entries');box.replaceChildren();
 for(const e of [...book.entries].reverse()){const s=el('section');
  const title=el('input',{type:'text',value:e.title,className:'title',maxLength:60});
  title.onchange=()=>edit({op:'rename',entry:e.id,title:title.value});
  const del=el('button',{textContent:'Delete'});
  del.onclick=()=>{if(confirm('Delete “'+e.title+'”?'))edit({op:'remove_entry',entry:e.id})};
  s.append(el('div',{className:'row'},title,del));
  if(e.kind=='note'){const t=el('textarea',{value:e.body,rows:6,maxLength:4000});
   const b=el('button',{textContent:'Save note'});b.onclick=()=>edit({op:'set_body',entry:e.id,text:t.value});
   s.append(t,el('div',{className:'row'},b))}
  else{for(const i of e.items){const c=el('input',{type:'checkbox',checked:i.done});
    c.onchange=()=>edit({op:'set_item',entry:e.id,item:i.id,done:c.checked});
    const t=el('input',{type:'text',value:i.text,maxLength:120});
    t.onchange=()=>edit(t.value.trim()?{op:'set_item',entry:e.id,item:i.id,text:t.value}:{op:'remove_item',entry:e.id,item:i.id});
    const x=el('button',{textContent:'×',title:'Remove'});x.onclick=()=>edit({op:'remove_item',entry:e.id,item:i.id});
    s.append(el('div',{className:'row'+(i.done?' done':'')},c,t,x))}
   const add=el('textarea',{rows:2,placeholder:'Add items, one per line'});
   const ab=el('button',{textContent:'Add'});ab.onclick=()=>{if(add.value.trim())edit({op:'add_items',entry:e.id,text:add.value})};
   const row=el('div',{className:'row'},ab);
   if(e.items.some(i=>i.done)){const cl=el('button',{textContent:'Clear ticked'});cl.onclick=()=>edit({op:'clear_done',entry:e.id});row.append(cl)}
   s.append(add,row)}
  box.append(s)}
 if(!book.entries.length)box.append(el('p',{textContent:'Nothing yet. Start with a new list or note.'}))}
async function load(quiet){try{const b=await call('/api/notes');if(b.seq!=seq)render(b);if(!quiet)msg('')}catch(x){msg(x.message)}}
function phoneZone(){
 const y=new Date().getFullYear(),day=864e5,off=t=>-new Date(t).getTimezoneOffset(),tr=[];
 const hm=(m,neg)=>{const a=Math.abs(m);return(neg?(m>0?'-':'+'):'')+Math.floor(a/60)+(a%60?':'+String(a%60).padStart(2,'0'):'')};
 let prev=off(Date.UTC(y,0,1));
 for(let t=Date.UTC(y,0,1)+day;t<=Date.UTC(y+1,0,1);t+=day){const o=off(t);if(o==prev)continue;
  let lo=t-day,hi=t;while(hi-lo>6e4){const m=lo+Math.floor((hi-lo)/12e4)*6e4;if(off(m)==prev)lo=m;else hi=m}
  tr.push({at:hi,from:prev,to:o});prev=o}
 const when=x=>{const d=new Date(x.at+x.from*6e4),mo=d.getUTCMonth()+1,dom=d.getUTCDate(),len=new Date(Date.UTC(y,mo,0)).getUTCDate();
  return 'M'+mo+'.'+(dom+7>len?5:Math.ceil(dom/7))+'.'+d.getUTCDay()+'/'+hm(d.getUTCHours()*60+d.getUTCMinutes(),false)};
 const up=tr.find(x=>x.to>x.from),down=tr.find(x=>x.to<x.from);
 const rule=tr.length==2&&up&&down?'STD'+hm(down.to,true)+'DST'+hm(up.to,true)+','+when(up)+','+when(down):'STD'+hm(off(Date.now()),true);
 const hc=new Intl.DateTimeFormat([],{hour:'numeric'}).resolvedOptions().hourCycle;
 return{name:Intl.DateTimeFormat().resolvedOptions().timeZone||'Local',rule,twelve_hour:hc?hc=='h12'||hc=='h11':/[ap]m/i.test(new Date(2020,0,1,13).toLocaleTimeString())}}
function showZone(p){$('zone').textContent=p.zone?p.zone+(p.twelve_hour?', 12-hour clock':', 24-hour clock'):'not set';
 try{$('phonezone').textContent='This phone: '+phoneZone().name}catch(x){$('phonezone').textContent='This browser didn\'t tell its time zone: '+x.message}}
async function setZone(first){try{const z=phoneZone(),p=await call('/api/zone',z);showZone(p);
 msg((first?'Pip didn\'t know the time zone, so it now uses this phone\'s: ':'Saved. Pip now uses ')+p.zone+'.')}catch(x){msg(x.message)}}
async function loadPlace(){try{const p=await call('/api/place');$('place').textContent=p.place||'not set';$('units').value=p.fahrenheit?'f':'c';
 showBday(p);showZone(p);if(!p.zone)setZone(true)}catch(x){msg(x.message)}}
$('setzone').onclick=()=>setZone(false);
const MONTHS=[...Array(12)].map((_,i)=>new Date(2000,i,1).toLocaleString([],{month:'long'}));
MONTHS.forEach((n,i)=>$('bdmonth').append(el('option',{value:i+1,textContent:n})));
for(let i=1;i<=31;i++)$('bdday').append(el('option',{value:i,textContent:i}));
function showBday(p){const m=p.birthday_month||0,d=p.birthday_day||0;$('bday').textContent=m?MONTHS[m-1]+' '+d:'not set';
 $('bdmonth').value=m;$('bdday').value=d}
async function setBday(m,d){try{showBday(await call('/api/birthday',{month:m,day:d}));msg(m?'Saved.':'Cleared.')}catch(x){msg(x.message)}}
$('setbday').onclick=()=>{const m=+$('bdmonth').value,d=+$('bdday').value;
 if(!m||!d||d>new Date(2000,m,0).getDate()){msg('Choose a month and a day it has.');return}setBday(m,d)};
$('clearbday').onclick=()=>setBday(0,0);
async function voiceFile(name){const r=await fetch('/api/voice/file?name='+encodeURIComponent(name),{headers:{'X-Pip-Token':token}});
 if(r.status==401){signedOut();throw new Error('Enter the PIN from Pip\'s screen again.')}
 if(!r.ok)throw new Error('Pip couldn\'t send that recording.');return r.blob()}
async function capFile(name){const r=await fetch('/api/captures/file?name='+encodeURIComponent(name),{headers:{'X-Pip-Token':token}});
 if(r.status==401){signedOut();throw new Error('Enter the PIN from Pip\'s screen again.')}
 if(!r.ok)throw new Error('Pip couldn\'t send that capture.');return r.blob()}
async function loadCaps(){try{const list=await call('/api/captures'),box=$('caps');box.replaceChildren();
 if(!list.length){box.append(el('p',{textContent:'None yet. Start one from Pip’s Wi-Fi tool, in the Listen view.'}));return}
 for(const c of list){const when=c.created_at?new Date(c.created_at*1000).toLocaleString():'Time unknown';
  const size=c.size>=1048576?(c.size/1048576).toFixed(1)+' MB':Math.round(c.size/1024)+' KB';
  const save=el('button',{textContent:'Download'});save.onclick=async()=>{try{const a=el('a',{href:URL.createObjectURL(await capFile(c.name)),download:c.name});document.body.append(a);a.click();a.remove()}catch(x){msg(x.message)}};
  const del=el('button',{textContent:'Delete'});del.onclick=async()=>{if(!confirm('Delete '+c.name+'?'))return;try{await call('/api/captures/delete',{name:c.name});loadCaps()}catch(x){msg(x.message)}};
  box.append(el('div',{className:'row'},el('span',{textContent:c.name+' · '+size+' · '+when}),save,del))}}catch(x){msg(x.message)}}
async function loadVoice(){try{const list=await call('/api/voice'),box=$('voice');box.replaceChildren();
 if(!list.length){box.append(el('p',{textContent:'None yet. Hold OK on Pip, or tap Quick note, and talk.'}));return}
 for(const n of list){const when=n.created_at?new Date(n.created_at*1000).toLocaleString():'Time unknown';
  const s=Math.round(n.duration_ms/1000),len=Math.floor(s/60)+':'+String(s%60).padStart(2,'0');
  const audio=el('audio',{controls:true,hidden:true});
  const play=el('button',{textContent:'Play'});play.onclick=async()=>{try{audio.src=URL.createObjectURL(await voiceFile(n.name));audio.hidden=false;play.remove();audio.play()}catch(x){msg(x.message)}};
  const save=el('button',{textContent:'Download'});save.onclick=async()=>{try{const a=el('a',{href:URL.createObjectURL(await voiceFile(n.name)),download:n.name});document.body.append(a);a.click();a.remove()}catch(x){msg(x.message)}};
  const del=el('button',{textContent:'Delete'});del.onclick=async()=>{if(!confirm('Delete the voice note from '+when+'?'))return;try{await call('/api/voice/delete',{name:n.name});loadVoice()}catch(x){msg(x.message)}};
  const text=n.text===undefined?el('p',{textContent:'Waiting for its text.'}):el('p',{textContent:n.text||'(No words heard.)'});
  const row=el('div',{className:'row'},el('span',{textContent:when+' \u00b7 '+len}),play,save,del);
  if(n.text){if(n.noted)row.append(el('span',{textContent:'In Notes'}));else{const note=el('button',{textContent:'Save as note'});
   note.onclick=async()=>{try{await call('/api/voice/note',{name:n.name});msg('Saved in Notes.');load();loadVoice()}catch(x){msg(x.message)}};row.append(note)}}
  if(n.added)row.append(el('span',{textContent:'Added to '+n.added}));
  box.append(row,text);
  if(n.suggest&&!n.added){const s=n.suggest;
   const list=el('input',{value:s.list,maxLength:60,title:'The list (a new one is made for a new name)'});
   const items=el('textarea',{value:s.items.join('\n'),rows:Math.min(8,s.items.length+1),title:'One item a line'});
   const add=el('button',{textContent:'Add to the list'});
   add.onclick=async()=>{const names=items.value.split('\n').map(t=>t.trim()).filter(Boolean),to=list.value.trim();
    try{await call('/api/voice/add',{name:n.name,list:to,items:names});msg('Added to '+to+'.');load();loadVoice()}catch(x){msg(x.message)}};
   box.append(el('div',{className:'row'},el('span',{textContent:s.new?'Add to a new list:':'Add to:'}),list),items,add)}
  box.append(audio)}}catch(x){}}
let books=[];
const size=n=>n>=1048576?(n/1048576).toFixed(1)+' MB':Math.max(1,Math.round(n/1024))+' KB';
async function loadBooks(){try{const r=await call('/api/books'),box=$('books');books=r.books;box.replaceChildren();
 if(!r.card){box.append(el('p',{textContent:'Pip has no microSD card in, or it isn\'t ready yet.'}));return}
 if(!books.length){box.append(el('p',{textContent:'None on the card yet.'}));return}
 for(const b of books){const del=el('button',{textContent:'Delete'});
  del.onclick=async()=>{if(!confirm('Delete “'+b.title+'” from Pip\'s card?'))return;
   try{await call('/api/books/delete',{name:b.file});msg('Deleted.');loadBooks()}catch(x){msg(x.message)}};
  const about=[b.author,size(b.size),b.percent>=0?b.percent+'% read':'',b.open?'open on Pip':''].filter(Boolean).join(' · ');
  box.append(el('div',{className:'row'},el('div',{className:'grow'},el('span',{textContent:b.title}),el('small',{textContent:about})),del))}}
 catch(x){}}
function sendBook(f){return new Promise((ok,fail)=>{const x=new XMLHttpRequest();
 x.open('POST','/api/books/upload?name='+encodeURIComponent(f.name));x.setRequestHeader('X-Pip-Token',token);
 x.upload.onprogress=e=>{if(e.lengthComputable)msg('Sending '+f.name+'… '+Math.round(e.loaded*100/e.total)+'%')};
 x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(e){}
  if(x.status==200)ok(j);else if(x.status==401){signedOut();fail(new Error('Enter the PIN from Pip\'s screen again.'))}
  else fail(new Error(j.error||'Pip refused '+f.name+'.'))};
 x.onerror=()=>fail(new Error('Sending '+f.name+' stopped, so Pip didn\'t keep it.'));x.send(f)})}
$('sendbook').onclick=async()=>{const files=[...$('bookfile').files];if(!files.length){msg('Choose a book first.');return}
 for(const f of files){if(!/\.(epub|txt)$/i.test(f.name)){msg(f.name+' isn\'t an EPUB or TXT book.');return}
  if(f.size>100*1048576){msg(f.name+' is bigger than 100 MB.');return}}
 let sent=0;
 for(const f of files){
  if(books.some(b=>b.file.toLowerCase()==f.name.toLowerCase())&&!confirm('Pip already has '+f.name+'. Replace it?'))continue;
  try{await sendBook(f);sent++}catch(x){msg(x.message);loadBooks();return}}
 $('bookfile').value='';loadBooks();
 msg(sent?(sent==1?'The book is on Pip.':sent+' books are on Pip.')+' Open the Reader in Pip\'s Tools.':'Nothing sent.')};
let pics=null,picImg=null,picCX=.5,picCY=.5,picLevels=null,picDrag=null,picQueued=false,picShapeSet=false;
const picW=()=>$('picshape').value=='p'?480:800,picH=()=>$('picshape').value=='p'?800:480;
async function loadPics(){try{pics=await call('/api/pictures');const box=$('pics');box.replaceChildren();
 $('sleepshow').value=pics.sleep;if(!picShapeSet)$('picshape').value=pics.portrait?'p':'l';
 if(!pics.card){box.append(el('p',{textContent:'Pip has no microSD card in, or it isn\'t ready yet.'}));return}
 if(!pics.pictures.length){box.append(el('p',{textContent:'None on the card yet.'}));return}
 for(const p of pics.pictures){const chosen=(pics.sleep=='picture'||pics.sleep=='both')&&p.file==pics.picture,show=el('button',{textContent:'Show'}),thumb=el('canvas',{hidden:true});
  show.onclick=async()=>{try{const r=await fetch('/api/pictures/file?name='+encodeURIComponent(p.file),{headers:{'X-Pip-Token':token}});
   if(r.status==401){signedOut();throw new Error('Enter the PIN from Pip\'s screen again.')}
   if(!r.ok)throw new Error('Pip couldn\'t send that picture.');drawP2b(new Uint8Array(await r.arrayBuffer()),thumb);thumb.hidden=false;show.remove()}catch(x){msg(x.message)}};
  const sleep=el('button',{textContent:chosen?'For sleep ✓':'For sleep'});sleep.disabled=chosen;
  sleep.onclick=()=>setSleep($('sleepshow').value=='both'?'both':'picture',p.file);
  const del=el('button',{textContent:'Delete'});del.onclick=async()=>{if(!confirm('Delete '+p.file.slice(0,-4)+' from Pip\'s card?'))return;
   try{await call('/api/pictures/delete',{name:p.file});msg('Deleted.');loadPics()}catch(x){msg(x.message)}};
  box.append(el('div',{className:'row'},el('span',{className:'grow',textContent:p.file.slice(0,-4)+(p.height>p.width?' (upright)':' (sideways)')}),show,sleep,del),thumb)}}
 catch(x){}}
function drawP2b(b,c){const W=b[8]|b[9]<<8,H=b[10]|b[11]<<8,k=4;c.width=W/k;c.height=H/k;c.style.width=(W/k)+'px';
 const g=c.getContext('2d'),d=g.createImageData(W/k,H/k);
 for(let y=0;y<H/k;y++)for(let x=0;x<W/k;x++){const i=y*k*W+x*k,v=((b[16+(i>>2)]>>(6-2*(i&3)))&3)*85,o=4*(y*W/k+x);d.data[o]=d.data[o+1]=d.data[o+2]=v;d.data[o+3]=255}
 g.putImageData(d,0,0)}
async function setSleep(show,file){try{await call('/api/pictures/sleep',{show,picture:file||(pics&&pics.picture)||''});
 msg(show=='pip'?'Pip will show itself snoozing.':'Pip will show that while it sleeps.');setTimeout(loadPics,1500)}catch(x){msg(x.message);loadPics()}}
$('sleepshow').onchange=()=>setSleep($('sleepshow').value,'');
function picDraw(){picQueued=false;if(!picImg)return;const W=picW(),H=picH(),c=$('picview');c.width=W;c.height=H;const g=c.getContext('2d');
 g.fillStyle='#fff';g.fillRect(0,0,W,H);
 const fit=$('picfit').checked,base=fit?Math.min(W/picImg.width,H/picImg.height):Math.max(W/picImg.width,H/picImg.height);
 const s=base*$('piczoom').value/100,w=picImg.width*s,h=picImg.height*s;
 if(w>W)picCX=Math.min(1-W/2/w,Math.max(W/2/w,picCX));else picCX=.5;
 if(h>H)picCY=Math.min(1-H/2/h,Math.max(H/2/h,picCY));else picCY=.5;
 g.drawImage(picImg,W/2-picCX*w,H/2-picCY*h,w,h);
 const d=g.getImageData(0,0,W,H),p=d.data,n=W*H,v=new Float32Array(n),L=+$('piclight').value,C=1+$('piccon').value/100;
 for(let i=0;i<n;i++)v[i]=(0.299*p[4*i]+0.587*p[4*i+1]+0.114*p[4*i+2]-128)*C+128+L;
 picLevels=new Uint8Array(n);
 for(let y=0;y<H;y++)for(let x=0;x<W;x++){const i=y*W+x,q=Math.max(0,Math.min(3,Math.round(v[i]/85))),e=v[i]-q*85;picLevels[i]=q;
  if(x+1<W)v[i+1]+=e*7/16;if(y+1<H){if(x>0)v[i+W-1]+=e*3/16;v[i+W]+=e*5/16;if(x+1<W)v[i+W+1]+=e/16}}
 for(let i=0;i<n;i++){p[4*i]=p[4*i+1]=p[4*i+2]=picLevels[i]*85;p[4*i+3]=255}
 g.putImageData(d,0,0)}
function picLater(){if(!picQueued){picQueued=true;requestAnimationFrame(picDraw)}}
for(const id of ['picshape','picfit','piczoom','piclight','piccon'])$(id).oninput=()=>{if(id=='picshape')picShapeSet=true;picLater()};
$('picfile').onchange=()=>{const f=$('picfile').files[0];if(!f)return;const img=new Image();
 img.onload=()=>{picImg=img;picCX=picCY=.5;$('piczoom').value=100;$('conv').hidden=false;$('picname').value=f.name.replace(/\.[^.]*$/,'').slice(0,48);picDraw()};
 img.onerror=()=>msg('This browser can\'t open that picture. Try a JPEG or PNG.');img.src=URL.createObjectURL(f)};
$('picview').onpointerdown=e=>{picDrag={x:e.clientX,y:e.clientY};$('picview').setPointerCapture(e.pointerId)};
$('picview').onpointermove=e=>{if(!picDrag||!picImg)return;const c=$('picview'),k=c.width/c.clientWidth,W=picW(),H=picH(),fit=$('picfit').checked;
 const s=(fit?Math.min(W/picImg.width,H/picImg.height):Math.max(W/picImg.width,H/picImg.height))*$('piczoom').value/100;
 picCX-=(e.clientX-picDrag.x)*k/(picImg.width*s);picCY-=(e.clientY-picDrag.y)*k/(picImg.height*s);picDrag={x:e.clientX,y:e.clientY};picLater()};
$('picview').onpointerup=$('picview').onpointercancel=()=>{picDrag=null};
$('sendpic').onclick=async()=>{if(!picLevels)return;const W=picW(),H=picH(),out=new Uint8Array(16+W*H/4);
 out.set([80,73,80,50,1]);out[8]=W&255;out[9]=W>>8;out[10]=H&255;out[11]=H>>8;
 for(let i=0;i<W*H;i++)out[16+(i>>2)]|=picLevels[i]<<(6-2*(i&3));
 const name=($('picname').value.trim()||'picture')+'.p2b';msg('Sending…');
 try{const r=await fetch('/api/pictures/upload?name='+encodeURIComponent(name),{method:'POST',headers:{'X-Pip-Token':token,'Content-Type':'application/octet-stream'},body:out});
  if(r.status==401){signedOut();throw new Error('Enter the PIN from Pip\'s screen again.')}
  const j=await r.json().catch(()=>({}));if(!r.ok)throw new Error(j.error||'Pip refused that picture.');
  msg('It\'s on Pip as '+j.saved.slice(0,-4)+'. See it in Pip\'s Tools, Images.');$('conv').hidden=true;$('picfile').value='';picImg=null;loadPics()}
 catch(x){msg(x.message)}};
const restarting='Pip is restarting. To use this page again, open it from Pip.';
async function loadInfo(){try{const i=await call('/api/info');$('fw').textContent=i.firmware+', built '+i.built}catch(x){}}
$('backup').onclick=async()=>{msg('Making a backup\u2026');
 try{const r=await fetch('/api/backup',{headers:{'X-Pip-Token':token}});
  if(r.status==401){signedOut();throw new Error('Enter the PIN from Pip\'s screen again.')}
  if(!r.ok)throw new Error((await r.json().catch(()=>({}))).error||'Pip couldn\'t make a backup.');
  const a=el('a',{href:URL.createObjectURL(await r.blob()),download:'pip-backup-'+new Date().toLocaleDateString('sv')+'.json'});
  document.body.append(a);a.click();a.remove();msg('The backup is in your downloads.')}catch(x){msg(x.message)}};
$('restore').onclick=async()=>{const f=$('restorefile').files[0];if(!f){msg('Choose a backup file first.');return}
 if(!confirm('Replace Pip\'s memories, Journal, notes and lists, Sudoku, life counter, reading places and settings with this backup? Pip restarts afterwards.'))return;
 try{msg('Restoring\u2026');await call('/api/restore',await f.text(),true);signedOut();msg('Restored. '+restarting)}catch(x){msg(x.message)}};
$('install').onclick=()=>{const f=$('fwfile').files[0];if(!f){msg('Choose a .bin file first.');return}
 if(!confirm('Install '+f.name+' on Pip? Pip restarts into it, and goes back to this firmware if it doesn\'t start properly.'))return;
 const x=new XMLHttpRequest();x.open('POST','/api/firmware');x.setRequestHeader('X-Pip-Token',token);
 x.upload.onprogress=e=>{if(e.lengthComputable)msg('Sending\u2026 '+Math.round(e.loaded*100/e.total)+'%')};
 x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(e){}
  if(x.status==200){signedOut();msg('Installed '+j.version+'. '+restarting)}
  else if(x.status==401){signedOut();msg('Enter the PIN from Pip\'s screen again.')}
  else msg(j.error||'Pip refused that file.')};
 x.onerror=()=>msg('The upload stopped. Nothing changed on Pip.');x.send(f);msg('Sending\u2026')};
$('setplace').onclick=async()=>{msg('Looking that up\u2026');
 try{const p=await call('/api/place',{query:$('query').value.trim(),fahrenheit:$('units').value=='f'});
  $('place').textContent=p.place;$('query').value='';msg('Saved. Pip shows the weather for '+p.place+'.')}catch(x){msg(x.message)}};
$('login').onsubmit=async ev=>{ev.preventDefault();
 try{const r=await fetch('/api/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({pin:$('pin').value})});
  const j=await r.json().catch(()=>({}));if(!r.ok)throw new Error(j.error||'Pip refused the PIN.');
  token=j.token;sessionStorage.setItem('pip',token);$('pin').value='';show();load();loadPlace();loadInfo();loadVoice();loadBooks();loadPics();loadCaps()}
 catch(x){msg(x.message||'Pip didn\'t answer.')}};
$('newlist').onclick=()=>{const n=prompt('Name of the new list?','Shopping');if(n!==null)edit({op:'add_list',title:n})};
$('newnote').onclick=()=>{const n=prompt('Title of the new note?','');if(n!==null)edit({op:'add_note',title:n,text:''})};
$('refresh').onclick=()=>{load();loadCaps()};
setInterval(()=>{if(token&&!document.hidden&&!document.activeElement.matches('input[type=text],textarea'))load(true)},5000);
show();if(token){load();loadPlace();loadInfo();loadVoice();loadBooks();loadPics();loadCaps()}
</script></body></html>)PAGE";

void common_headers(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
}

esp_err_t send_json(httpd_req_t *req, const char *status, const std::string &json)
{
    common_headers(req);
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    return httpd_resp_send(req, json.data(), static_cast<ssize_t>(json.size()));
}

esp_err_t send_error(httpd_req_t *req, const char *status, const char *message)
{
    char body[200];
    std::snprintf(body, sizeof(body), "{\"error\":\"%s\"}", message);  // messages are ours: no quotes in them
    return send_json(req, status, body);
}

// Reads a request body of at most `limit` bytes into `out`.
bool read_body(httpd_req_t *req, size_t limit, std::string &out)
{
    if (req->content_len > limit) {
        return false;
    }
    out.resize(req->content_len);
    size_t got = 0;
    while (got < req->content_len) {
        const int n = httpd_req_recv(req, out.data() + got, req->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            return false;
        }
        got += n;
    }
    return true;
}

bool same(const char *a, const char *b, size_t length)
{
    uint8_t diff = 0;
    for (size_t i = 0; i < length; ++i) {
        diff |= static_cast<uint8_t>(a[i] ^ b[i]);
    }
    return diff == 0;
}

// True for a request carrying the current session's token.
bool authorised(httpd_req_t *req)
{
    char token[40] = "";
    if (httpd_req_get_hdr_value_str(req, "X-Pip-Token", token, sizeof(token)) != ESP_OK ||
        std::strlen(token) != sizeof(s_token) - 1) {
        return false;
    }
    Lock lock;
    const int64_t now = esp_timer_get_time();
    if (s_token[0] == '\0' || now - s_token_used_us > kSessionIdleUs) {
        s_token[0] = '\0';
        return false;
    }
    if (!same(token, s_token, sizeof(s_token) - 1)) {
        return false;
    }
    s_token_used_us = now;
    return true;
}

esp_err_t handle_page(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    common_headers(req);
    httpd_resp_set_hdr(req, "Content-Security-Policy",
                       "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
                       "connect-src 'self'; media-src blob:; img-src blob:; form-action 'none'; frame-ancestors 'none'");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, kPage, HTTPD_RESP_USE_STRLEN);
}

esp_err_t handle_login(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    std::string body;
    if (!read_body(req, 256, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    // {"pin":"123456"}: take the six digits after "pin".
    char pin[8] = "";
    const size_t at = body.find("\"pin\"");
    if (at != std::string::npos) {
        size_t digits = 0;
        for (size_t i = at + 5; i < body.size() && digits < 6; ++i) {
            if (body[i] >= '0' && body[i] <= '9') {
                pin[digits++] = body[i];
            } else if (digits > 0) {
                break;
            }
        }
    }
    Lock lock;
    if (s_pin[0] == '\0' || std::strlen(pin) != 6 || !same(pin, s_pin, 6)) {
        if (++s_bad_pins >= kMaxBadPins) {
            s_bad_pins = 0;
            s_pin_reset = true;  // the service shows a new PIN
            ESP_LOGW(kTag, "phone page: %d wrong PINs; a new PIN goes on the screen", kMaxBadPins);
            return send_error(req, "403 Forbidden", "Too many wrong PINs. Pip shows a new one now.");
        }
        ESP_LOGW(kTag, "phone page: wrong PIN");
        return send_error(req, "403 Forbidden", "Wrong PIN. Check Pip's screen.");
    }
    s_bad_pins = 0;
    uint8_t random[16];
    esp_fill_random(random, sizeof(random));
    for (size_t i = 0; i < sizeof(random); ++i) {
        std::snprintf(s_token + 2 * i, 3, "%02x", random[i]);
    }
    s_token_used_us = esp_timer_get_time();
    ESP_LOGI(kTag, "phone page: signed in");
    std::string reply = "{\"token\":\"";
    reply += s_token;
    reply += "\"}";
    return send_json(req, "200 OK", reply);
}

esp_err_t handle_notes(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const std::string notes = s_hooks.read != nullptr ? s_hooks.read() : std::string();
    if (notes.empty()) {
        return send_error(req, "503 Service Unavailable", "Pip is busy. Try again.");
    }
    return send_json(req, "200 OK", notes);
}

esp_err_t handle_edit(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, kMaxEditBody, body)) {
        return send_error(req, "400 Bad Request", "That change is too big.");
    }
    std::string notes;
    if (s_hooks.edit == nullptr || !s_hooks.edit(body, notes)) {
        return send_error(req, "400 Bad Request",
                          "Pip couldn't make that change. It may be gone already, or a limit is reached.");
    }
    return send_json(req, "200 OK", notes);
}

esp_err_t handle_place_get(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const Status status = pip::net::status();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "place", status.place);
    cJSON_AddBoolToObject(root, "fahrenheit", status.fahrenheit);
    cJSON_AddStringToObject(root, "zone", status.zone_name);
    cJSON_AddBoolToObject(root, "twelve_hour", status.twelve_hour);
    cJSON_AddNumberToObject(root, "birthday_month", status.birthday_month);
    cJSON_AddNumberToObject(root, "birthday_day", status.birthday_day);
    char *text = cJSON_PrintUnformatted(root);
    const std::string json = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(root);
    return send_json(req, "200 OK", json);
}

// {"query":"Springfield","fahrenheit":true}; an empty query changes the units only.
esp_err_t handle_place_set(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 512, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *query = cJSON_GetObjectItemCaseSensitive(root, "query");
    const cJSON *fahrenheit = cJSON_GetObjectItemCaseSensitive(root, "fahrenheit");
    char text[64] = "";
    const bool ok = cJSON_IsString(query) && std::strlen(query->valuestring) < sizeof(text) && cJSON_IsBool(fahrenheit);
    if (ok) {
        std::snprintf(text, sizeof(text), "%s", query->valuestring);
    }
    const bool in_fahrenheit = cJSON_IsTrue(fahrenheit);
    cJSON_Delete(root);
    if (!ok) {
        return send_error(req, "400 Bad Request", "Enter a town or postal code of at most 60 characters.");
    }
    char label[80];
    if (!page_set_place(text, in_fahrenheit, label, sizeof(label), kPlaceWaitMs)) {
        return send_error(req, "400 Bad Request", label);  // our own sentences, without quotes
    }
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "place", label);
    char *reply_text = cJSON_PrintUnformatted(reply);
    const std::string json = reply_text != nullptr ? reply_text : "{}";
    cJSON_free(reply_text);
    cJSON_Delete(reply);
    return send_json(req, "200 OK", json);
}

// {"name":"America/New_York","rule":"STD+5DST+4,M3.2.0/2,M11.1.0/2","twelve_hour":true},
// worked out by the page from the phone's own zone.
esp_err_t handle_zone_set(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 512, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    const cJSON *rule = cJSON_GetObjectItemCaseSensitive(root, "rule");
    const cJSON *twelve_hour = cJSON_GetObjectItemCaseSensitive(root, "twelve_hour");
    const bool ok = cJSON_IsString(name) && cJSON_IsString(rule) && cJSON_IsBool(twelve_hour) &&
                    page_set_zone(name->valuestring, rule->valuestring, cJSON_IsTrue(twelve_hour));
    cJSON_Delete(root);
    if (!ok) {
        return send_error(req, "400 Bad Request", "Pip couldn't use that time zone.");
    }
    const Status status = pip::net::status();
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "zone", status.zone_name);
    cJSON_AddBoolToObject(reply, "twelve_hour", status.twelve_hour);
    char *reply_text = cJSON_PrintUnformatted(reply);
    const std::string json = reply_text != nullptr ? reply_text : "{}";
    cJSON_free(reply_text);
    cJSON_Delete(reply);
    return send_json(req, "200 OK", json);
}

// {"month":11,"day":19}, or {"month":0,"day":0} to clear it (plan §3.11).
esp_err_t handle_birthday_set(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 128, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *month = cJSON_GetObjectItemCaseSensitive(root, "month");
    const cJSON *day = cJSON_GetObjectItemCaseSensitive(root, "day");
    const bool ok = cJSON_IsNumber(month) && cJSON_IsNumber(day) && month->valuedouble == month->valueint &&
                    day->valuedouble == day->valueint && page_set_birthday(month->valueint, day->valueint);
    cJSON_Delete(root);
    if (!ok) {
        return send_error(req, "400 Bad Request", "Pip couldn't use that date.");
    }
    const Status status = pip::net::status();
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddNumberToObject(reply, "birthday_month", status.birthday_month);
    cJSON_AddNumberToObject(reply, "birthday_day", status.birthday_day);
    char *reply_text = cJSON_PrintUnformatted(reply);
    const std::string json = reply_text != nullptr ? reply_text : "{}";
    cJSON_free(reply_text);
    cJSON_Delete(reply);
    return send_json(req, "200 OK", json);
}

esp_err_t handle_info(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const esp_app_desc_t *app = esp_app_get_description();
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "firmware", app->version);
    cJSON_AddStringToObject(root, "built", (std::string(app->date) + " " + app->time).c_str());
    char *text = cJSON_PrintUnformatted(root);
    const std::string json = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(root);
    return send_json(req, "200 OK", json);
}

esp_err_t handle_backup(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const std::string backup = s_hooks.backup != nullptr ? s_hooks.backup() : std::string();
    if (backup.empty()) {
        return send_error(req, "503 Service Unavailable", "Pip couldn't make a backup. Try again.");
    }
    httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"pip-backup.json\"");
    ESP_LOGI(kTag, "phone page: backup sent (%u bytes)", static_cast<unsigned>(backup.size()));
    return send_json(req, "200 OK", backup);
}

esp_err_t handle_restore(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, kMaxBackupBody, body)) {
        return send_error(req, "400 Bad Request", "That file is too big for a backup, or didn't arrive in one piece.");
    }
    std::string problem;
    if (s_hooks.restore == nullptr || !s_hooks.restore(body, problem)) {
        return send_error(req, "400 Bad Request", problem.empty() ? "Pip couldn't restore that." : problem.c_str());
    }
    return send_json(req, "200 OK", "{\"restarting\":true}");
}

esp_err_t handle_voice_list(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    return send_json(req, "200 OK", s_hooks.voice_list != nullptr ? s_hooks.voice_list() : "[]");
}

// GET /api/voice/file?name=v1793978193.wav: the WAV, streamed from the card.
esp_err_t handle_voice_file(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    char query[64] = "";
    char name[32] = "";
    httpd_req_get_url_query_str(req, query, sizeof(query));
    httpd_query_key_value(query, "name", name, sizeof(name));
    const std::string path = s_hooks.voice_path != nullptr ? s_hooks.voice_path(name) : std::string();
    FILE *file = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return send_error(req, "404 Not Found", "That recording isn't on the card.");
    }
    common_headers(req);
    httpd_resp_set_type(req, "audio/wav");
    std::vector<char> chunk(4096);
    esp_err_t result = ESP_OK;
    size_t n = 0;
    while (result == ESP_OK && (n = std::fread(chunk.data(), 1, chunk.size(), file)) > 0) {
        result = httpd_resp_send_chunk(req, chunk.data(), static_cast<ssize_t>(n));
        s_last_use_us = esp_timer_get_time();
    }
    std::fclose(file);
    return result == ESP_OK ? httpd_resp_send_chunk(req, nullptr, 0) : result;
}

// {"name":"v1793978193.wav"}
esp_err_t handle_voice_delete(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 256, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    const bool deleted = cJSON_IsString(name) && s_hooks.voice_delete != nullptr && s_hooks.voice_delete(name->valuestring);
    cJSON_Delete(root);
    if (!deleted) {
        return send_error(req, "400 Bad Request", "Pip couldn't delete that recording.");
    }
    return send_json(req, "200 OK", "{\"deleted\":true}");
}

// POST /api/voice/note {"name":...}: a transcribed note's text into Notes.
esp_err_t handle_voice_note(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 256, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    const bool saved = cJSON_IsString(name) && s_hooks.voice_note != nullptr && s_hooks.voice_note(name->valuestring);
    cJSON_Delete(root);
    if (!saved) {
        return send_error(req, "400 Bad Request", "Pip couldn't save that into Notes. Are the notes full?");
    }
    return send_json(req, "200 OK", "{\"saved\":true}");
}

// POST /api/voice/add {"name":...,"list":...,"items":[...]}: a transcribed
// note's items, as the page edited them, onto a list in Notes.
esp_err_t handle_voice_add(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 6 * 1024, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "list");
    const cJSON *items = cJSON_GetObjectItemCaseSensitive(root, "items");
    bool ok = cJSON_IsString(name) && cJSON_IsString(list) && std::strlen(list->valuestring) > 0 &&
              std::strlen(list->valuestring) <= 60 && cJSON_IsArray(items) && cJSON_GetArraySize(items) > 0 &&
              cJSON_GetArraySize(items) <= 30;
    std::vector<std::string> names;
    const cJSON *item = nullptr;
    cJSON_ArrayForEach(item, items)
    {
        ok = ok && cJSON_IsString(item) && std::strlen(item->valuestring) <= 120;
        if (ok) {
            names.emplace_back(item->valuestring);
        }
    }
    std::string problem = "Pip couldn't add those.";
    ok = ok && s_hooks.voice_add != nullptr && s_hooks.voice_add(name->valuestring, list->valuestring, names, problem);
    cJSON_Delete(root);
    if (!ok) {
        return send_error(req, "400 Bad Request", problem.c_str());
    }
    return send_json(req, "200 OK", "{\"added\":true}");
}

// Up to `size` bytes of the body, waiting through slow moments; <= 0 when it stopped.
int receive(httpd_req_t *req, uint8_t *into, size_t size)
{
    for (int waits = 0;; ++waits) {
        const int n = httpd_req_recv(req, reinterpret_cast<char *>(into), size);
        if (n != HTTPD_SOCK_ERR_TIMEOUT || waits >= kRecvWaits) {
            return n;
        }
    }
}

esp_err_t handle_books(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const std::string list = s_hooks.books_list != nullptr ? s_hooks.books_list() : std::string();
    if (list.empty()) {
        return send_error(req, "503 Service Unavailable", "Pip is busy with its card. Try again.");
    }
    return send_json(req, "200 OK", list);
}

// A book's body, pulled by the Reader's side as it writes to the card.
struct BookBody {
    httpd_req_t *req;
    size_t received = 0;
};

int receive_book(void *context, uint8_t *into, size_t room)
{
    auto *body = static_cast<BookBody *>(context);
    const size_t left = body->req->content_len - body->received;
    if (left == 0) {
        return 0;
    }
    const int n = receive(body->req, into, std::min(room, left));
    if (n > 0) {
        body->received += static_cast<size_t>(n);
        s_last_use_us = esp_timer_get_time();  // keeps the page open
    }
    return n;
}

// POST /api/books/upload?name=Moby%20Dick.epub with the file as the body.
esp_err_t handle_book_upload(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    char query[480] = "";
    char name[400] = "";
    BookBody body{req};
    std::string saved;
    std::string problem;
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK || !form_value(query, "name", name, sizeof(name))) {
        problem = "The book's name didn't arrive. Try a shorter file name.";
    } else if (req->content_len == 0) {
        problem = "That file is empty.";
    } else if (req->content_len > kMaxBook) {
        problem = "That file is bigger than 100 MB, too big for Pip.";
    } else if (s_hooks.book_upload == nullptr ||
               !s_hooks.book_upload(name, req->content_len, receive_book, &body, saved, problem)) {
        if (problem.empty()) {
            problem = "Pip couldn't keep that book.";
        }
    }
    if (!problem.empty()) {
        // Read the rest, so the page hears why.
        std::vector<uint8_t> chunk(1024);
        while (req->content_len <= kMaxBook && body.received < req->content_len &&
               receive_book(&body, chunk.data(), chunk.size()) > 0) {
        }
        ESP_LOGW(kTag, "phone page: a book wasn't kept after %u of %u bytes", static_cast<unsigned>(body.received),
                 static_cast<unsigned>(req->content_len));
        return send_error(req, "400 Bad Request", problem.c_str());
    }
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "saved", saved.c_str());
    char *text = cJSON_PrintUnformatted(reply);
    const std::string json = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(reply);
    return send_json(req, "200 OK", json);
}

// {"name":"pg2701-images-3.epub"}
esp_err_t handle_book_delete(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 1024, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    std::string problem = "Pip couldn't delete that book.";
    const bool deleted = cJSON_IsString(name) && s_hooks.book_delete != nullptr &&
                         s_hooks.book_delete(name->valuestring, problem);
    cJSON_Delete(root);
    if (!deleted) {
        return send_error(req, "400 Bad Request", problem.c_str());
    }
    return send_json(req, "200 OK", "{\"deleted\":true}");
}

// The raw image as the body (pip_firmware.bin from a build).
esp_err_t handle_firmware(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const size_t total = req->content_len;
    if (total < kMinFirmware) {
        return send_error(req, "400 Bad Request", "That file is too small to be firmware.");
    }
    std::vector<uint8_t> chunk(4096);
    size_t received = 0;
    while (received < update::Upload::kHeadBytes) {
        const int n = receive(req, chunk.data() + received, update::Upload::kHeadBytes - received);
        if (n <= 0) {
            return send_error(req, "400 Bad Request", "The upload stopped. Nothing changed.");
        }
        received += n;
    }
    update::Upload upload;
    if (const char *why = upload.begin(chunk.data(), received, total)) {
        ESP_LOGW(kTag, "phone page: firmware refused: %s", why);
        while (total <= kMaxDrain && received < total) {
            const int n = receive(req, chunk.data(), std::min(chunk.size(), total - received));
            if (n <= 0) {
                break;
            }
            received += n;
        }
        return send_error(req, "400 Bad Request", why);
    }
    page_set_update(0, upload.version());
    esp_err_t result = upload.write(chunk.data(), received);
    int shown = 0;
    while (result == ESP_OK && received < total) {
        const int n = receive(req, chunk.data(), std::min(chunk.size(), total - received));
        if (n <= 0) {
            result = ESP_ERR_INVALID_SIZE;
            break;
        }
        result = upload.write(chunk.data(), n);
        received += n;
        s_last_use_us = esp_timer_get_time();  // keeps the page open
        const int percent = static_cast<int>(received * 100 / total);
        if (percent >= shown + 5) {
            shown = percent;
            page_set_update(percent, upload.version());
        }
    }
    if (result == ESP_OK) {
        result = upload.finish();
    } else {
        upload.abort();
    }
    if (result != ESP_OK) {
        page_set_update(-1, "");
        ESP_LOGW(kTag, "phone page: firmware not installed after %u of %u bytes: %s", static_cast<unsigned>(received),
                 static_cast<unsigned>(total), esp_err_to_name(result));
        return send_error(req, "400 Bad Request",
                          "Pip couldn't install that firmware, so nothing changed. The upload may have stopped, or the "
                          "file is damaged.");
    }
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "version", upload.version());
    char *text = cJSON_PrintUnformatted(reply);
    const std::string json = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(reply);
    const esp_err_t sent = send_json(req, "200 OK", json);
    page_request_restart();  // after the reply, so the page hears it first
    return sent;
}

esp_err_t handle_pictures(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    const std::string list = s_hooks.pictures_list != nullptr ? s_hooks.pictures_list() : std::string();
    if (list.empty()) {
        return send_error(req, "503 Service Unavailable", "Pip is busy with its card. Try again.");
    }
    return send_json(req, "200 OK", list);
}

// POST /api/pictures/upload?name=Beach.jpg with the .p2b the page made as the body.
esp_err_t handle_picture_upload(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    char query[480] = "";
    char name[400] = "";
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK || !form_value(query, "name", name, sizeof(name))) {
        std::snprintf(name, sizeof(name), "picture");
    }
    std::string body;
    if (req->content_len != kPictureBytes || !read_body(req, kPictureBytes, body)) {
        return send_error(req, "400 Bad Request", "That isn't a whole picture from this page. Try again.");
    }
    std::string saved;
    std::string problem = "Pip couldn't keep that picture.";
    if (s_hooks.picture_upload == nullptr || !s_hooks.picture_upload(name, body, saved, problem)) {
        return send_error(req, "400 Bad Request", problem.c_str());
    }
    cJSON *reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "saved", saved.c_str());
    char *text = cJSON_PrintUnformatted(reply);
    const std::string json = text != nullptr ? text : "{}";
    cJSON_free(text);
    cJSON_Delete(reply);
    return send_json(req, "200 OK", json);
}

// GET /api/pictures/file?name=Beach.p2b: the picture's file, for the page to draw.
esp_err_t handle_picture_file(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    char query[200] = "";
    char name[80] = "";
    httpd_req_get_url_query_str(req, query, sizeof(query));
    form_value(query, "name", name, sizeof(name));
    std::string bytes;
    if (s_hooks.picture_read == nullptr || !s_hooks.picture_read(name, bytes)) {
        return send_error(req, "404 Not Found", "That picture isn't on the card.");
    }
    common_headers(req);
    httpd_resp_set_type(req, "application/octet-stream");
    return httpd_resp_send(req, bytes.data(), static_cast<ssize_t>(bytes.size()));
}

// {"name":"Beach.p2b"}
esp_err_t handle_picture_delete(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 512, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    std::string problem = "Pip couldn't delete that picture.";
    const bool deleted = cJSON_IsString(name) && s_hooks.picture_delete != nullptr &&
                         s_hooks.picture_delete(name->valuestring, problem);
    cJSON_Delete(root);
    if (!deleted) {
        return send_error(req, "400 Bad Request", problem.c_str());
    }
    return send_json(req, "200 OK", "{\"deleted\":true}");
}

// {"show":"both","picture":"Beach.p2b"}
esp_err_t handle_picture_sleep(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 512, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *show = cJSON_GetObjectItemCaseSensitive(root, "show");
    const cJSON *picture = cJSON_GetObjectItemCaseSensitive(root, "picture");
    std::string problem = "Pip couldn't use that.";
    const bool ok = cJSON_IsString(show) && cJSON_IsString(picture) && s_hooks.picture_sleep != nullptr &&
                    s_hooks.picture_sleep(show->valuestring, picture->valuestring, problem);
    cJSON_Delete(root);
    if (!ok) {
        return send_error(req, "400 Bad Request", problem.c_str());
    }
    return send_json(req, "200 OK", "{\"saved\":true}");
}

// GET /api/captures: the capture files on the card (name, size, modified time).
esp_err_t handle_captures_list(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    return send_json(req, "200 OK", s_hooks.captures_list != nullptr ? s_hooks.captures_list() : "[]");
}

// GET /api/captures/file?name=c1793978193-0.pcap: the capture, downloaded.
esp_err_t handle_capture_file(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    char query[96] = "";
    char name[48] = "";
    httpd_req_get_url_query_str(req, query, sizeof(query));
    httpd_query_key_value(query, "name", name, sizeof(name));
    const std::string path = s_hooks.capture_path != nullptr ? s_hooks.capture_path(name) : std::string();
    FILE *file = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return send_error(req, "404 Not Found", "That capture isn't on the card.");
    }
    common_headers(req);
    httpd_resp_set_type(req, "application/vnd.tcpdump.pcap");
    char disposition[96];
    std::snprintf(disposition, sizeof(disposition), "attachment; filename=\"%s\"", name);
    httpd_resp_set_hdr(req, "Content-Disposition", disposition);
    std::vector<char> chunk(4096);
    esp_err_t result = ESP_OK;
    size_t n = 0;
    while (result == ESP_OK && (n = std::fread(chunk.data(), 1, chunk.size(), file)) > 0) {
        result = httpd_resp_send_chunk(req, chunk.data(), static_cast<ssize_t>(n));
        s_last_use_us = esp_timer_get_time();
    }
    std::fclose(file);
    return result == ESP_OK ? httpd_resp_send_chunk(req, nullptr, 0) : result;
}

// {"name":"c1793978193-0.pcap"}
esp_err_t handle_capture_delete(httpd_req_t *req)
{
    s_last_use_us = esp_timer_get_time();
    if (!authorised(req)) {
        return send_error(req, "401 Unauthorized", "Sign in with the PIN.");
    }
    std::string body;
    if (!read_body(req, 256, body)) {
        return send_error(req, "400 Bad Request", "That didn't arrive in one piece.");
    }
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    const bool deleted =
        cJSON_IsString(name) && s_hooks.capture_delete != nullptr && s_hooks.capture_delete(name->valuestring);
    cJSON_Delete(root);
    if (!deleted) {
        return send_error(req, "400 Bad Request", "Pip couldn't delete that capture.");
    }
    return send_json(req, "200 OK", "{\"deleted\":true}");
}

void start_mdns()
{
    if (mdns_init() != ESP_OK) {
        ESP_LOGW(kTag, "mDNS didn't start; the phone page is only at Pip's address");
        return;
    }
    s_mdns = true;
    mdns_hostname_set("pip");
    mdns_instance_name_set("Pip");
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
}

}  // namespace

void editor_set_hooks(const PageHooks &hooks)
{
    s_hooks = hooks;
}

void editor_open(const char *pin)
{
    if (s_lock == nullptr) {
        s_lock = xSemaphoreCreateMutex();
    }
    {
        Lock lock;
        std::snprintf(s_pin, sizeof(s_pin), "%s", pin);
        s_bad_pins = 0;
        s_pin_reset = false;
        s_token[0] = '\0';
    }
    s_last_use_us = esp_timer_get_time();
    esp_log_level_set("httpd_uri", ESP_LOG_ERROR);
    esp_log_level_set("httpd_txrx", ESP_LOG_ERROR);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.lru_purge_enable = true;
    config.max_uri_handlers = 32;  // room for later pages
    ESP_ERROR_CHECK(httpd_start(&s_server, &config));
    const struct {
        const char *uri;
        httpd_method_t method;
        esp_err_t (*handler)(httpd_req_t *);
    } routes[] = {
        {"/", HTTP_GET, handle_page},
        {"/api/login", HTTP_POST, handle_login},
        {"/api/notes", HTTP_GET, handle_notes},
        {"/api/edit", HTTP_POST, handle_edit},
        {"/api/place", HTTP_GET, handle_place_get},
        {"/api/place", HTTP_POST, handle_place_set},
        {"/api/zone", HTTP_POST, handle_zone_set},
        {"/api/birthday", HTTP_POST, handle_birthday_set},
        {"/api/info", HTTP_GET, handle_info},
        {"/api/backup", HTTP_GET, handle_backup},
        {"/api/restore", HTTP_POST, handle_restore},
        {"/api/firmware", HTTP_POST, handle_firmware},
        {"/api/voice", HTTP_GET, handle_voice_list},
        {"/api/voice/file", HTTP_GET, handle_voice_file},
        {"/api/voice/delete", HTTP_POST, handle_voice_delete},
        {"/api/voice/note", HTTP_POST, handle_voice_note},
        {"/api/voice/add", HTTP_POST, handle_voice_add},
        {"/api/books", HTTP_GET, handle_books},
        {"/api/books/upload", HTTP_POST, handle_book_upload},
        {"/api/books/delete", HTTP_POST, handle_book_delete},
        {"/api/pictures", HTTP_GET, handle_pictures},
        {"/api/pictures/upload", HTTP_POST, handle_picture_upload},
        {"/api/pictures/file", HTTP_GET, handle_picture_file},
        {"/api/pictures/delete", HTTP_POST, handle_picture_delete},
        {"/api/pictures/sleep", HTTP_POST, handle_picture_sleep},
        {"/api/captures", HTTP_GET, handle_captures_list},
        {"/api/captures/file", HTTP_GET, handle_capture_file},
        {"/api/captures/delete", HTTP_POST, handle_capture_delete},
    };
    for (const auto &route : routes) {
        httpd_uri_t uri = {};
        uri.uri = route.uri;
        uri.method = route.method;
        uri.handler = route.handler;
        ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri));
    }
    start_mdns();
}

void editor_close()
{
    if (s_server != nullptr) {
        httpd_stop(s_server);
        s_server = nullptr;
    }
    if (s_mdns) {
        mdns_free();
        s_mdns = false;
    }
    Lock lock;
    wipe(s_token, sizeof(s_token));
    s_pin[0] = '\0';
}

bool editor_take_pin_reset()
{
    Lock lock;
    const bool reset = s_pin_reset;
    s_pin_reset = false;
    return reset;
}

void editor_set_pin(const char *pin)
{
    Lock lock;
    std::snprintf(s_pin, sizeof(s_pin), "%s", pin);  // an open session stays open
}

int64_t editor_last_use_us()
{
    return s_last_use_us;
}

}  // namespace pip::net
