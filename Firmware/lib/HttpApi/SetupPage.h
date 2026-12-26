#pragma once
// VisionX V1 - Module 21: the Wi-Fi setup page (GET /setup), served only on
// the setup access point. Plain HTML and JavaScript stored in flash; it talks
// to /api/setup/* on the same origin and writes every SSID with textContent.
// Passwords are sent once (POST) and never shown or returned.

namespace visionx {

const char kSetupPage[] = R"VXPAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>VisionX Wi-Fi setup</title>
<style>
:root{--bg:#f3f5f7;--card:#fff;--ink:#16202a;--muted:#5b6875;--line:#d5dce3;--accent:#1d6fe0;--ok:#17803d;--bad:#c3262f}
@media (prefers-color-scheme:dark){:root{--bg:#10151b;--card:#1a2129;--ink:#e6ebf0;--muted:#97a3b0;--line:#2b3540;--accent:#4b8df0;--ok:#4cc777;--bad:#ff6b72}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,-apple-system,sans-serif}
main{max-width:520px;margin:0 auto;padding:16px;display:grid;gap:14px}
h1{font-size:20px;margin:4px 0}h2{font-size:16px;margin:0 0 8px}
section{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px}
ul{list-style:none;margin:0;padding:0;display:grid;gap:6px}
li{display:flex;justify-content:space-between;align-items:center;gap:8px;padding:8px 10px;border:1px solid var(--line);border-radius:9px}
li .n{font-weight:600;overflow-wrap:anywhere}li .m{color:var(--muted);font-size:13px;white-space:nowrap}
button{font:inherit;font-weight:600;padding:9px 14px;border-radius:9px;border:1px solid var(--accent);background:var(--accent);color:#fff;cursor:pointer}
button.alt{background:transparent;color:var(--accent)}button.small{padding:5px 10px;font-size:14px}
label{display:block;margin:8px 0 4px;color:var(--muted);font-size:14px}
input[type=text],input[type=password]{width:100%;font:inherit;padding:9px 10px;border-radius:9px;border:1px solid var(--line);background:var(--bg);color:var(--ink)}
.check{display:flex;gap:8px;align-items:center;color:var(--ink);font-size:15px}
.row{display:flex;flex-wrap:wrap;gap:8px;margin-top:10px}
.msg{min-height:1.2em;font-size:14px;margin:8px 0 0}.ok{color:var(--ok)}.bad{color:var(--bad)}
.muted{color:var(--muted);font-size:14px;margin:6px 0 0}
</style></head><body><main>
<h1>VisionX Wi-Fi setup</h1>
<p class="muted">Add the networks the glasses should join. Passwords stay on the glasses and are never shown again.</p>
<section><h2>Networks nearby</h2><ul id="scan"></ul>
<div class="row"><button class="alt" id="rescan" type="button">Scan again</button></div>
<p class="muted">Scanning turns this setup network off for a few seconds. Your phone or computer reconnects to it afterwards (same name and password).</p></section>
<section><h2>Add a network</h2>
<label for="ssid">Network name (SSID)</label><input id="ssid" type="text" autocomplete="off" autocapitalize="off" spellcheck="false" maxlength="32">
<label for="pass">Password (leave empty for an open network)</label><input id="pass" type="password" autocomplete="new-password" maxlength="63">
<label class="check"><input id="phone" type="checkbox"> This is my phone's hotspot</label>
<div class="row"><button id="save" type="button">Save network</button></div><p id="msg" class="msg" role="status"></p></section>
<section><h2>Saved on the glasses</h2><ul id="saved"></ul></section>
<section><div class="row"><button id="finish" type="button">Done: join my network</button></div>
<p class="muted">The glasses close this setup network and join the best saved network.</p><p id="done" class="msg" role="status"></p></section>
</main><script>
(function(){
function $(i){return document.getElementById(i);}
function el(t,c,x){var e=document.createElement(t);if(c)e.className=c;if(x!==undefined)e.textContent=x;return e;}
function say(n,t,ok){n.textContent=t;n.className='msg '+(ok?'ok':'bad');}
function api(m,p,b){var o={method:m,headers:{'Accept':'application/json'}};if(b!==undefined){o.headers['Content-Type']='application/json';o.body=JSON.stringify(b);}
return fetch(p,o).then(function(r){return r.json().catch(function(){return {};}).then(function(j){if(!r.ok)throw new Error(j&&j.error&&j.error.message?j.error.message:'HTTP '+r.status);return j;});});}
function load(){api('GET','/api/setup/state').then(function(s){
var scan=$('scan');scan.textContent='';(s.scan&&s.scan.networks||[]).forEach(function(n){if(!n.ssid)return;var li=el('li');li.appendChild(el('span','n',n.ssid));
li.appendChild(el('span','m',n.rssiDbm+' dBm'+(n.secured?'':' open')+(n.saved?' saved':'')));li.addEventListener('click',function(){$('ssid').value=n.ssid;$('pass').focus();});scan.appendChild(li);});
if(!scan.children.length)scan.appendChild(el('li','m','No networks found. Type the name below or scan again.'));
var saved=$('saved');saved.textContent='';(s.saved||[]).forEach(function(n){var li=el('li');li.appendChild(el('span','n',n.ssid+(n.phoneHotspot?' (phone)':'')));
var b=el('button','alt small','Forget');b.type='button';b.addEventListener('click',function(){api('POST','/api/setup/delete',{slot:n.slot}).then(load,function(e){say($('msg'),e.message,false);});});li.appendChild(b);saved.appendChild(li);});
if(!saved.children.length)saved.appendChild(el('li','m','Nothing saved yet.'));
},function(e){say($('msg'),'Could not load: '+e.message,false);});}
$('save').addEventListener('click',function(){var ssid=$('ssid').value,pass=$('pass').value;
if(!ssid){say($('msg'),'Enter the network name.',false);return;}
if(pass&&(pass.length<8||pass.length>63)){say($('msg'),'A Wi-Fi password has 8 to 63 characters.',false);return;}
api('POST','/api/setup/networks',{ssid:ssid,password:pass,phoneHotspot:$('phone').checked}).then(function(){$('pass').value='';say($('msg'),'Saved "'+ssid+'".',true);load();},function(e){say($('msg'),e.message,false);});});
$('rescan').addEventListener('click',function(){api('POST','/api/setup/rescan').then(function(){say($('msg'),'Scanning. Reconnect to the setup network if needed, then reload this page.',true);},function(e){say($('msg'),e.message,false);});});
$('finish').addEventListener('click',function(){api('POST','/api/setup/finish').then(function(){say($('done'),'Setup closed. The glasses are joining your network; this page stops working now.',true);},function(e){say($('done'),e.message,false);});});
load();})();
</script></body></html>
)VXPAGE";

}  // namespace visionx
