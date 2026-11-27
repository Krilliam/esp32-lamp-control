#pragma once
// Pagina di configurazione Wi-Fi integrata nel firmware (funziona anche senza LittleFS).
static const char SETUP_HTML[] = R"HTML(<!doctype html><html lang="it"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Configurazione Wi-Fi</title>
<style>body{font-family:system-ui,sans-serif;max-width:480px;margin:0 auto;padding:16px;background:#f4f5f7;color:#222}
h1{font-size:1.3em}.card{background:#fff;border-radius:10px;padding:14px;margin:12px 0;box-shadow:0 1px 3px #0002}
input,select,button{width:100%;box-sizing:border-box;padding:10px;margin:6px 0;font-size:1em;border-radius:8px;border:1px solid #ccc}
button{background:#2563eb;color:#fff;border:0}small{color:#666}#msg{font-weight:600}</style></head><body>
<h1>Hub lampade &mdash; Wi-Fi</h1>
<div class="card"><div id="st">...</div></div>
<div class="card"><label>Rete</label><select id="ssids"><option value="">(scansione...)</option></select>
<input id="ssid" placeholder="Nome rete (SSID)"><input id="pass" type="password" placeholder="Password">
<button onclick="save()">Salva e connetti</button><div id="msg"></div>
<small>Dopo la connessione la pagina principale sarà su <b>http://lampade.local</b> o sull'IP indicato sopra.
L'access point di configurazione si spegne 2 minuti dopo la connessione.</small></div>
<p><a href="/">Pagina principale</a></p>
<script>
const $=id=>document.getElementById(id);
async function st(){try{const s=await (await fetch('/api/status')).json();
$('st').innerHTML='Wi-Fi: '+(s.wifi.connected?('connesso a <b>'+s.wifi.ssid+'</b> &mdash; IP <b>'+s.wifi.ip+'</b>'):'non connesso')+
(s.wifi.ap?'<br>Access point: '+s.wifi.ap_ssid:'');}catch(e){}}
async function scan(){try{const r=await (await fetch('/api/wifi/scan')).json();const sel=$('ssids');sel.innerHTML='<option value="">-- scegli --</option>';
r.networks.forEach(n=>{const o=document.createElement('option');o.value=n.ssid;o.textContent=n.ssid+' ('+n.rssi+' dBm)'+(n.secure?' 🔒':'');sel.appendChild(o);});
sel.onchange=()=>{$('ssid').value=sel.value};}catch(e){}}
async function save(){const b={ssid:$('ssid').value,pass:$('pass').value};$('msg').textContent='Connessione in corso...';
const r=await fetch('/api/wifi',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(b)});
$('msg').textContent=r.ok?'Credenziali salvate. Attendi qualche secondo...':'Errore';setTimeout(st,6000);setTimeout(st,12000);}
st();scan();setInterval(st,5000);
</script></body></html>)HTML";

static const char NOFS_HTML[] = R"HTML(<!doctype html><html lang="it"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Hub lampade</title></head>
<body style="font-family:system-ui;max-width:520px;margin:auto;padding:16px">
<h1>Pagina web non caricata</h1><p>Il filesystem LittleFS è vuoto. Caricalo con
<code>pio run -t uploadfs</code> oppure carica <code>littlefs.bin</code> qui sotto.</p>
<input type="file" id="f"><button onclick="up()">Carica filesystem</button><p id="m"></p>
<p><a href="/setup">Configurazione Wi-Fi</a> &middot; <a href="/api/log">Log (JSON)</a></p>
<script>async function up(){const f=document.getElementById('f').files[0];if(!f)return;document.getElementById('m').textContent='Caricamento...';
const r=await fetch('/api/ota?target=fs',{method:'POST',body:f});document.getElementById('m').textContent=r.ok?'Fatto, ricarica la pagina':'Errore';}</script>
</body></html>)HTML";
