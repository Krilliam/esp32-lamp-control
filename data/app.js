'use strict';
const $ = (s, el = document) => el.querySelector(s);
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
let state = {tab: localStorage.getItem('tab') || 'remotes'};

function toast(msg, ms = 2500) { const t = $('#toast'); t.textContent = msg; t.style.display = 'block'; clearTimeout(t._h); t._h = setTimeout(() => t.style.display = 'none', ms); }

function getToken() { try { return localStorage.getItem('token') || ''; } catch (e) { return ''; } }
function setToken(t) { try { t ? localStorage.setItem('token', t) : localStorage.removeItem('token'); } catch (e) {} }
let askingToken = false;
async function api(path, opts = {}) {
  const o = {method: opts.method || (opts.body !== undefined ? 'POST' : 'GET'), headers: {}};
  if (opts.raw !== undefined) o.body = opts.raw;
  else if (opts.body !== undefined) { o.headers['Content-Type'] = 'application/json'; o.body = JSON.stringify(opts.body); }
  const tok = getToken(); if (tok) o.headers['Authorization'] = 'Bearer ' + tok;
  const r = await fetch(path, o);
  let j = null; try { j = await r.json(); } catch (e) {}
  if (r.status === 401 && !askingToken) {
    askingToken = true;
    const t = prompt('Questo hub è protetto da token. Inserisci il token:');
    askingToken = false;
    if (t !== null) { setToken(t.trim()); return api(path, opts); }
  }
  if (!r.ok) throw Object.assign(new Error((j && j.error) || ('HTTP ' + r.status)), {status: r.status, data: j});
  return j;
}

function showTab(t) {
  state.tab = t; localStorage.setItem('tab', t);
  document.querySelectorAll('#tabs button').forEach(b => b.classList.toggle('on', b.dataset.tab === t));
  document.querySelectorAll('main > section').forEach(s => s.classList.toggle('hidden', s.id !== 'tab-' + t));
  refresh();
}
document.querySelectorAll('#tabs button').forEach(b => b.onclick = () => showTab(b.dataset.tab));

function fmtAge(ms) { if (ms < 1500) return 'ora'; if (ms < 60000) return Math.round(ms / 1000) + ' s fa'; return Math.round(ms / 60000) + ' min fa'; }

// ---------------------------------------------------------------- rilevati
async function loadDetected() {
  const all = $('#det-all').checked ? '?all=1' : '';
  const d = await api('/api/detected' + all);
  if ($('#det-new').checked) d.detected = d.detected.filter(x => !x.saved_remote);
  // ordine fisso (prima i salvati, poi per chiave): l'elenco non "salta" a ogni aggiornamento
  d.detected.sort((a, b) => (!!b.saved_remote - !!a.saved_remote) || a.key.localeCompare(b.key));
  const el = $('#det-list');
  if (!d.detected.length) { el.innerHTML = '<div class="card mut">Nessun dispositivo rilevato. Premi un tasto del telecomando vicino all\'ESP32.</div>'; return; }
  el.innerHTML = d.detected.map(x => `
    <div class="card">
      <h3>${x.saved_remote ? '<span class="badge ok">salvato</span>' : '<span class="badge new">nuovo telecomando rilevato</span>'}
        ${x.protocol === 'fanlamp' ? '<span class="badge fl">' + (String(x.decoded || '').startsWith('remote_v4') ? 'remote_v4' : 'FanLamp') + '</span>' : '<span class="badge">raw</span>'}
        <span class="mono">${esc(x.address)}</span><span class="mut">${esc(x.addr_type)}${x.addr_kind ? ' / ' + esc(x.addr_kind) : ''}</span>
        ${x.age_ms < 3000 ? '<span class="badge ok">attivo ora</span>' : ''}</h3>
      <div class="mut">RSSI <b>${x.rssi} dBm</b> · ${esc(x.pdu)} · ${x.flags !== undefined ? 'flags 0x' + x.flags.toString(16).toUpperCase().padStart(2, '0') + ' · ' : ''}
        ${x.company ? 'company 0x' + esc(x.company) + ' · ' : ''}${x.presses} pressioni · ${x.packets} pacchetti
        (ultima raffica: ${x.burst_packets} pacchetti, ${x.burst_distinct} payload diversi) · ${fmtAge(x.age_ms)}</div>
      ${x.payload !== undefined ? `<div>Payload: <code>${esc(x.payload)}</code></div>` : ''}
      ${x.decoded ? `<div>${x.protocol === 'fanlamp' ? 'Decodificato' : 'Identificato da'}: <code>${esc(x.decoded)}</code></div>` : ''}
      <div class="mut">Advertising completo: <code>${esc(x.adv)}</code></div>
      ${typeof detectedActions === 'function' ? detectedActions(x) : ''}
    </div>`).join('');
}
// "Trova il mio telecomando": confronta i contatori prima e dopo 10 s di pressioni
async function findRemote10s() {
  const before = await api('/api/detected?all=1');
  const base = {};
  before.detected.forEach(x => base[x.key] = {p: x.presses, k: x.packets});
  openModal(`<h3>Trova il mio telecomando</h3>
    <div class="learnbox" id="fr-box">Premi <b>più volte</b> (5-6 volte, con una pausa di un secondo) lo stesso tasto del
      telecomando, vicino all'hub… <b id="fr-s">10</b> s</div>
    <div id="fr-res"></div><div class="row" style="margin-top:10px"><button class="sec" onclick="closeModal()">Chiudi</button></div>`);
  for (let s = 10; s > 0; s--) { const el = $('#fr-s'); if (!el) return; el.textContent = s; await new Promise(r => setTimeout(r, 1000)); }
  if (!$('#fr-box')) return;
  const after = await api('/api/detected?all=1');
  // un telecomando trasmette una raffica di più pacchetti per ogni pressione; i beacon uno solo ogni tanto
  const cands = after.detected.map(x => {
    const b = base[x.key] || {p: 0, k: 0};
    return Object.assign(x, {delta: x.presses - b.p, pk: x.packets - b.k});
  }).filter(x => x.delta >= 2 && x.delta <= 30 && x.pk / x.delta >= 3)
    .sort((a, b) => b.delta - a.delta || b.rssi - a.rssi).slice(0, 3);
  $('#fr-box').innerHTML = cands.length ? `Trovato${cands.length > 1 ? 'i ' + cands.length + ' candidati (il primo è il più probabile)' : ''}:`
    : 'Nessun dispositivo ha trasmesso più volte. Avvicinati all\'hub e riprova (e controlla le pile del telecomando).';
  $('#fr-res').innerHTML = cands.map((x, i) => `<div class="card">
    <h3>${i === 0 ? '⭐ ' : ''}${x.protocol === 'fanlamp' ? '<span class="badge fl">FanLamp</span>' : '<span class="badge">raw</span>'}
      <span class="mono">${esc(x.address)}</span></h3>
    <div class="mut">${x.delta} pressioni in 10 s · RSSI ${x.rssi} dBm${x.decoded ? ' · ' + esc(x.decoded) : ''}</div>
    ${x.saved_remote ? `<div>Già salvato${typeof findRemote === 'function' && findRemote(x.saved_remote) ? ' come <b>' + esc(findRemote(x.saved_remote).name) + '</b>' : ''}.</div>`
      : `<button class="small" onclick="closeModal();saveDetected('${esc(x.key)}')">Salva come telecomando…</button>`}</div>`).join('');
}

async function clearDetected() { await api('/api/detected/clear', {body: {}}); loadDetected(); }

// ---------------------------------------------------------------- log
let logNext = 0;
async function loadLog() {
  const d = await api('/api/log?since=' + logNext);
  logNext = d.next;
  if (d.lines.length) {
    const el = $('#log');
    el.textContent += d.lines.join('\n') + '\n';
    if (el.textContent.length > 200000) el.textContent = el.textContent.slice(-150000);
    if ($('#log-follow').checked) el.scrollTop = el.scrollHeight;
  }
}
function copyLog() { navigator.clipboard.writeText($('#log').textContent).then(() => toast('Log copiato')); }

// ---------------------------------------------------------------- stato
async function loadInfo() {
  const s = await api('/api/status');
  $('#hdrst').textContent = s.wifi.connected ? s.wifi.ip : 'AP';
  if (s.platform === 'linux' && !state.linuxUI) {
    // versione Linux (Banana Pi / Raspberry Pi): niente OTA né captive portal, si aggiorna con install.sh
    state.linuxUI = true;
    $('#ota-card').innerHTML = '<h3>Aggiornamento</h3><div class="mut">Versione Linux (' + esc(s.board) +
      '): aggiorna dalla scheda con <code>cd esp32-lamp-control && git pull && sudo ./' + esc(s.board) + '/install.sh</code>. ' +
      'Il Wi-Fi si configura dal sistema operativo. "Riavvia" riavvia solo il servizio.</div>';
    $('#wifi-card').classList.add('hidden');
  }
  if (state.tab !== 'info') return;
  $('#info').innerHTML = `<table>
    <tr><th>Versione</th><td>${esc(s.version)}</td></tr>
    <tr><th>Wi-Fi</th><td>${s.wifi.connected ? 'connesso a ' + esc(s.wifi.ssid) + ' (' + s.wifi.rssi + ' dBm), IP ' + esc(s.wifi.ip) : 'non connesso'}${s.wifi.ap ? '<br>AP: ' + esc(s.wifi.ap_ssid) : ''}</td></tr>
    <tr><th>Nome</th><td>http://${esc(s.hostname)}.local</td></tr>
    <tr><th>BLE</th><td>${s.ble.ready ? 'pronto' : 'non pronto'}, indirizzo pubblico ${esc(s.ble.public_addr)}, pacchetti persi ${s.ble.dropped}</td></tr>
    ${s.platform === 'linux' ? '<tr><th>Scheda</th><td>' + esc(s.board) + ' (Linux)</td></tr>' : ''}
    <tr><th>Memoria</th><td>${Math.round(s.heap_free / 1024)} KB liberi (min ${Math.round(s.heap_min / 1024)} KB)</td></tr>
    <tr><th>Uptime</th><td>${Math.floor(s.uptime_s / 3600)} h ${Math.floor(s.uptime_s / 60) % 60} min</td></tr></table>`;
}

// ---------------------------------------------------------------- ciclo
const loaders = {detected: loadDetected, log: loadLog, info: loadInfo};
async function refresh() {
  if (state.busyUI) return;  // non ridisegnare mentre un modale è aperto
  try { await (loaders[state.tab] || (() => {}))(); } catch (e) { console.warn(e); }
}
function openModal(html) { $('#modal-body').innerHTML = html; $('#modal').classList.remove('hidden'); state.busyUI = true; }
function closeModal() { $('#modal').classList.add('hidden'); state.busyUI = false; if (state.onClose) { const f = state.onClose; state.onClose = null; f(); } refresh(); }
setInterval(refresh, 1500);
setInterval(() => loadInfo().catch(() => {}), 10000);
$('#det-all').onchange = loadDetected;
$('#det-new').onchange = loadDetected;
window.addEventListener('load', () => { showTab(state.tab); loadInfo().catch(() => {}); });
