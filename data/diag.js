'use strict';
// Scheda "Diagnostica": analisi dei byte e strategie di trasmissione alternative.
let dgKey = '', dgHist = null, dgCounter = 0;
const hexToBytes = h => (h.replace(/[^0-9a-f]/gi, '').match(/../g) || []).map(x => parseInt(x, 16));
const bytesToHex = b => b.map(x => x.toString(16).toUpperCase().padStart(2, '0')).join('');

async function diagSources() {
  const det = await api('/api/detected');
  if (!remotes.length) await loadRemotes().catch(() => {});
  const opts = [];
  remotes.forEach(r => r.key && opts.push([r.key, '★ ' + r.name + ' (' + r.key + ')']));
  det.detected.forEach(d => { if (!opts.some(o => o[0] === d.key)) opts.push([d.key, d.key + ' · RSSI ' + d.rssi]); });
  const sel = $('#dg-src'), cur = dgKey || sel.value;
  sel.innerHTML = opts.map(([k, l]) => `<option value="${esc(k)}" ${k === cur ? 'selected' : ''}>${esc(l)}</option>`).join('');
}
async function diagWatch() {
  dgKey = $('#dg-src').value;
  await api('/api/diag/watch', {body: {key: dgKey}});
  const r = diagRemote();
  if (r && r.address) { $('#dg-addr').value = r.address; $('#dg-atype').value = r.addr_type || 'random'; }
  else if (dgKey.startsWith('raw:')) $('#dg-addr').value = dgKey.slice(4);
  toast('Registrazione avviata: premi i tasti del telecomando');
  loadDiag();
}
const diagRemote = () => remotes.find(r => r.key && r.key === dgKey);

// pulsante salvato più vicino (distanza di Hamming tra frame della stessa lunghezza)
function nearestButton(r, bytes) {
  if (!r || r.protocol !== 'raw') return null;
  let best = null, bd = 1e9;
  r.buttons.forEach(b => {
    const f = hexToBytes(b.data.adv || ''); if (f.length !== bytes.length) return;
    const d = f.reduce((n, x, i) => n + (x !== bytes[i]), 0);
    if (d < bd) { bd = d; best = {b, d}; }
  });
  return best;
}

function renderBytes(bytes, prev, varying) {
  return '<span class="bytes">' + bytes.map((x, i) => {
    const cls = prev && prev.length === bytes.length && prev[i] !== x ? 'd1' : (varying && varying.has(i) ? 'd2' : '');
    return `<span class="${cls}" title="byte ${i}">${x.toString(16).toUpperCase().padStart(2, '0')}</span>`;
  }).join('') + '</span>';
}
function indexRow(n) { return '<span class="bytes mut">' + Array.from({length: n}, (_, i) => `<span>${String(i).padStart(2, '0')}</span>`).join('') + '</span>'; }

function buttonVarying(r) {
  const set = new Set();
  if (!r || r.protocol !== 'raw') return set;
  const fr = r.buttons.map(b => hexToBytes(b.data.adv || '')).filter(f => f.length);
  if (fr.length < 2) return set;
  for (let i = 0; i < fr[0].length; i++) if (fr.some(f => f[i] !== fr[0][i])) set.add(i);
  return set;
}

async function loadDiag() {
  if (!$('#dg-src').options.length) await diagSources();
  const h = await api('/api/diag/history');
  dgHist = h; dgKey = h.key;
  const r = diagRemote();
  const vary = buttonVarying(r);
  if (!h.key) { $('#dg-hist').textContent = 'Nessuna sorgente in registrazione.'; return; }
  let prev = null, maxLen = 0;
  const groups = {};  // byte che cambiano tra pressioni dello stesso pulsante
  const rows = h.bursts.map((b, i) => {
    const f0 = hexToBytes(b.frames[0] || ''); maxLen = Math.max(maxLen, f0.length);
    const nb = nearestButton(r, f0);
    if (nb && nb.d <= 2) (groups[nb.b.name] = groups[nb.b.name] || []).push(f0);
    const out = `<tr><td>${i + 1}</td><td>${fmtAge(b.age_ms)}<br><span class="mut">${b.packets} pkt · ${b.duration_ms} ms · ${b.rssi} dBm</span></td>
      <td>${renderBytes(f0, prev, vary)}${b.frames.slice(1).map(f => '<br>' + renderBytes(hexToBytes(f), f0)).join('')}
        ${b.decoded ? `<div class="mut">${esc(b.decoded)}</div>` : ''}</td>
      <td>${nb && nb.d <= 2 ? esc(nb.b.name) + (nb.d ? ` <span class="mut">(≠${nb.d})</span>` : ' ✓') : '?'}</td>
      <td><button class="small sec" onclick="diagUse(${i})">usa</button></td></tr>`;
    prev = f0; return out;
  }).reverse();
  $('#dg-hist').innerHTML = rows.length ? `<table><tr><th>#</th><th>quando</th><th>${indexRow(maxLen)}</th><th>pulsante</th><th></th></tr>${rows.join('')}</table>`
    : `In ascolto di <code>${esc(h.key)}</code>: premi un tasto…`;
  // analisi per colonna
  const counter = new Set();
  Object.values(groups).forEach(g => { for (let k = 1; k < g.length; k++) g[k].forEach((x, i) => { if (g[0][i] !== x) counter.add(i); }); });
  const allf = h.bursts.map(b => hexToBytes(b.frames[0] || '')).filter(f => f.length === maxLen);
  const changing = new Set(); allf.forEach(f => f.forEach((x, i) => { if (x !== allf[0][i]) changing.add(i); }));
  const list = s => [...s].sort((a, b) => a - b).join(', ') || '—';
  const rolling = h.bursts.filter(b => b.frames.length > 1).length;
  $('#dg-analysis').innerHTML = `<h3>Analisi</h3>
    <div>Byte che cambiano tra le pressioni registrate: <b>${list(changing)}</b></div>
    <div>Byte che cambiano tra i pulsanti salvati (comando): <b>${list(vary)}</b></div>
    <div>Byte che cambiano tra pressioni dello <b>stesso</b> pulsante (contatore/rolling code?): <b>${list(counter)}</b></div>
    <div class="mut">${rolling ? rolling + ' raffiche contengono più payload diversi (il pacchetto cambia durante la pressione).' : 'Il payload è costante all\'interno di ogni raffica.'}
      ${counter.size ? 'Prova la strategia "byte incrementato" su questi indici.' : 'Se lo stesso tasto produce sempre lo stesso pacchetto, il replay esatto dovrebbe bastare: se non funziona il problema è l\'indirizzo o la temporizzazione.'}</div>`;
  if (counter.size && $('#dg-idx').value === '') $('#dg-idx').value = [...counter][0];
  // pulsanti salvati
  $('#dg-buttons').innerHTML = r && r.protocol === 'raw' && r.buttons.length ? `<h3>Pulsanti salvati di ${esc(r.name)}</h3><table>
    ${r.buttons.map(b => { const f = hexToBytes(b.data.adv || ''); return `<tr><td>${esc(b.name)}</td><td>${renderBytes(f, null, vary)}</td>
      <td><button class="small sec" onclick="diagUseButton(${b.id})">usa</button></td></tr>`; }).join('')}</table>` : '';
  const sv = $('#dg-save');
  if (r && r.protocol === 'raw' && !sv.innerHTML)
    sv.innerHTML = `<div class="row" style="margin-top:8px"><span class="mut">Salva la strategia "byte incrementato" nel pulsante:</span>
      <select id="dg-btn">${r.buttons.map(b => `<option value="${b.id}">${esc(b.name)}</option>`).join('')}</select>
      <button class="small sec" onclick="diagSaveStrategy()">Salva</button></div>`;
}
function diagUse(i) { $('#dg-adv').value = dgHist.bursts[i].frames[0]; dgCounter = 0; }
function diagUseButton(bid) { const b = diagRemote().buttons.find(x => x.id === bid); $('#dg-adv').value = b.data.adv; dgCounter = 0; }

async function diagSend() {
  let bytes = hexToBytes($('#dg-adv').value);
  if (!bytes.length) { toast('Inserisci un pacchetto'); return; }
  if ($('#dg-strat').value === 'inc') {
    const i = Number($('#dg-idx').value), st = Number($('#dg-step').value || 1);
    if (!(i >= 0 && i < bytes.length)) { toast('Indice fuori dal pacchetto'); return; }
    dgCounter++; bytes[i] = (bytes[i] + st * dgCounter) & 0xFF;
  }
  const body = {adv: bytesToHex(bytes), duration: Number($('#dg-dur').value), interval: Number($('#dg-int').value),
    clone: $('#dg-clone').checked, address: $('#dg-addr').value.trim() || undefined, addr_type: $('#dg-atype').value};
  const r = diagRemote(); if (r) body.remote_id = r.id;
  try { await api('/api/diag/send', {body}); $('#dg-sent').innerHTML = 'inviato <code>' + body.adv + '</code>'; }
  catch (e) { toast(e.status === 409 ? 'Trasmissione in corso' : 'Errore: ' + e.message); }
}
async function diagSaveStrategy() {
  const r = diagRemote(), bid = Number($('#dg-btn').value), b = r.buttons.find(x => x.id === bid);
  const tx = Object.assign({}, b.tx, {strategy: 'increment', inc_index: Number($('#dg-idx').value)});
  await api('/api/button/save', {body: {remote_id: r.id, id: bid, tx}});
  toast('Strategia salvata in "' + b.name + '"');
  loadRemotes(true);
}
loaders.diag = loadDiag;
const _showTab2 = showTab;
showTab = t => { if (t === 'diag') diagSources().catch(() => {}); _showTab2(t); };

// ---------------------------------------------------------------- impostazioni: backup e OTA
async function exportCfg() {
  const tok = getToken();
  const r = await fetch('/api/config/export', {headers: tok ? {Authorization: 'Bearer ' + tok} : {}});
  if (!r.ok) { toast('Errore ' + r.status); return; }
  const blob = await r.blob(), a = document.createElement('a');
  a.href = URL.createObjectURL(blob); a.download = 'lampade-backup-' + new Date().toISOString().slice(0, 10) + '.json'; a.click();
}
async function importCfg() {
  const f = $('#imp-file').files[0]; if (!f) { toast('Scegli un file'); return; }
  const mode = $('#imp-mode').value;
  if (mode === 'replace' && !confirm('Sostituire TUTTI i telecomandi con quelli del file?')) return;
  try { const r = await api('/api/config/import?mode=' + mode, {method: 'POST', raw: await f.text()}); toast('Importati ' + r.imported + ' telecomandi'); loadRemotes(true); }
  catch (e) { toast('Errore: ' + e.message); }
}
async function resetCfg() {
  if (!confirm('Cancellare tutti i telecomandi e i pulsanti?')) return;
  await api('/api/config/reset', {body: {}}); toast('Cancellati'); loadRemotes(true);
}
function otaUpload(kind) {
  const f = $(kind === 'fs' ? '#ota-fs' : '#ota-fw').files[0]; if (!f) { toast('Scegli il file .bin'); return; }
  const x = new XMLHttpRequest(), prog = $('#ota-prog');
  x.open('POST', '/api/ota' + (kind === 'fs' ? '?target=fs' : ''));
  const tok = getToken(); if (tok) x.setRequestHeader('Authorization', 'Bearer ' + tok);
  prog.style.display = 'block'; prog.value = 0; $('#ota-msg').textContent = 'Caricamento…';
  x.upload.onprogress = e => { if (e.lengthComputable) prog.value = e.loaded * 100 / e.total; };
  x.onload = () => {
    let j = {}; try { j = JSON.parse(x.responseText); } catch (e) {}
    $('#ota-msg').textContent = x.status === 200 ? (j.reboot ? 'Firmware caricato: riavvio in corso, ricarica la pagina tra 15 s.' : 'Filesystem aggiornato: ricarica la pagina.') : 'Errore: ' + (j.error || x.status);
  };
  x.onerror = () => { $('#ota-msg').textContent = 'Errore di rete'; };
  x.send(f);
}
