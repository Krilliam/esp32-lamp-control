'use strict';
// Scheda "Telecomandi": telecomandi salvati, pulsanti, apprendimento, modifica.
let remotes = [];
let remSig = '';

const protoBadge = (p, r) => p === 'fanlamp' ? '<span class="badge fl">' + (r && r.params && r.params.codec === 'remote_v4' ? 'remote_v4' : 'FanLamp') + '</span>' : '<span class="badge">raw</span>';
const srcName = s => ({physical: 'telecomando fisico', web: 'pagina web', api: 'API'}[s] || s);
const findRemote = id => remotes.find(r => r.id === id);
// valori ereditati (default del protocollo, poi quelli del telecomando) mostrati come placeholder
const txDefaults = r => Object.assign(r.protocol === 'raw' ? {duration: 400, interval: 20, repeats: 1, gap: 100}
  : {duration: 750, interval: 30, repeats: 1, gap: 100}, r.tx);

async function loadRemotes(force) {
  const d = await api('/api/remotes/full');
  remotes = d.remotes;
  // ridisegna solo se cambia qualcosa di visibile
  const sig = JSON.stringify(d.remotes.map(r => [r, Math.round((r.rx_age_ms || 0) / 5000)])) + $('#edit-mode').checked;
  if (!force && sig === remSig) return;
  remSig = sig;
  renderRemotes();
}

function lastLine(r) {
  if (!r.last) return '';
  let when = '';
  if (r.last.epoch) when = new Date(r.last.epoch * 1000).toLocaleString();
  return `<div class="last">Ultimo pulsante: <b>${esc(r.last.button)}</b> (${esc(srcName(r.last.source))}${when ? ', ' + esc(when) : ''})</div>`;
}

function renderRemotes() {
  const edit = $('#edit-mode').checked;
  const el = $('#rem-list');
  $('#rem-hint').textContent = remotes.length ? 'Tocca un pulsante per inviarlo alla lampada.' : '';
  let h = '';
  if (!remotes.length)
    h += `<div class="card">Nessun telecomando salvato. Vai su <a href="#" onclick="showTab('detected');return false">Rilevati</a>,
      premi un tasto del telecomando fisico e salvalo con un nome.</div>`;
  remotes.forEach((r, i) => {
    h += `<div class="card"><h3>${esc(r.name)} ${protoBadge(r.protocol, r)}
      ${r.address ? `<span class="mono mut">${esc(r.address)}</span>` : ''}
      ${r.rx_age_ms !== undefined && r.rx_age_ms < 3000 ? '<span class="badge ok">in ricezione</span>' : ''}</h3>
      ${lastLine(r)}
      <div class="btnrow">`;
    r.buttons.forEach((b, j) => {
      const btn = `<button class="press" onclick="pressBtn(${r.id},${b.id},this)">${esc(b.name)}</button>`;
      if (!edit) { h += btn; return; }
      h += `<span class="btnwrap">${btn}<span class="tools">
        <button title="sposta a sinistra" ${j === 0 ? 'disabled' : ''} onclick="moveButton(${r.id},${j},-1)">◀</button>
        <button title="modifica" onclick="editButton(${r.id},${b.id})">✎</button>
        <button title="ri-apprendi" onclick="learnModal(${r.id},${b.id})">⟳</button>
        <button title="sposta a destra" ${j === r.buttons.length - 1 ? 'disabled' : ''} onclick="moveButton(${r.id},${j},1)">▶</button>
      </span></span>`;
    });
    h += `<button class="sec press" onclick="learnModal(${r.id},0)">+ aggiungi pulsante</button>`;
    if (typeof extraRemoteButtons === 'function') h += extraRemoteButtons(r);
    h += `</div>`;
    if (edit) h += `<div class="row" style="margin-top:8px">
        <button class="sec small" onclick="editRemote(${r.id})">✎ Modifica telecomando</button>
        <button class="sec small" ${i === 0 ? 'disabled' : ''} onclick="moveRemote(${i},-1)">▲</button>
        <button class="sec small" ${i === remotes.length - 1 ? 'disabled' : ''} onclick="moveRemote(${i},1)">▼</button>
        <span class="mut">id ${r.id} · slug <code>${esc(r.slug)}</code></span></div>`;
    h += `</div>`;
  });
  if (typeof remotesFooter === 'function') h += remotesFooter(edit);
  if (edit) h += `<div class="card"><button class="sec" onclick="newRemoteModal()">+ Nuovo telecomando manuale (raw)</button></div>`;
  el.innerHTML = h;
}
$('#edit-mode').onchange = () => loadRemotes(true);

async function pressBtn(rid, bid, el) {
  if (el) el.disabled = true;
  try { await api('/api/button/test', {body: {remote_id: rid, id: bid}}); toast('Inviato ✓', 1200); }
  catch (e) { toast(e.status === 409 ? 'Trasmissione già in corso, riprova' : 'Errore: ' + e.message); }
  finally { if (el) setTimeout(() => el.disabled = false, 300); loadRemotes(); }
}

async function moveRemote(i, d) {
  const ids = remotes.map(r => r.id);
  [ids[i], ids[i + d]] = [ids[i + d], ids[i]];
  await api('/api/remote/reorder', {body: {ids}});
  loadRemotes(true);
}
async function moveButton(rid, j, d) {
  const ids = findRemote(rid).buttons.map(b => b.id);
  [ids[j], ids[j + d]] = [ids[j + d], ids[j]];
  await api('/api/button/reorder', {body: {remote_id: rid, ids}});
  loadRemotes(true);
}

// ---------------------------------------------------------------- parametri TX
function txFields(tx, inherit) {
  const v = k => tx && tx[k] !== undefined ? tx[k] : '';
  return `<div class="row">
    <div><label>Durata raffica (ms)</label><input id="tx-duration" type="number" min="0" max="10000" value="${v('duration')}" placeholder="${inherit.duration ?? ''}" style="width:110px"></div>
    <div><label>Intervallo (ms, min 20)</label><input id="tx-interval" type="number" min="0" max="1000" value="${v('interval')}" placeholder="${inherit.interval ?? ''}" style="width:110px"></div>
    <div><label>Ripetizioni</label><input id="tx-repeats" type="number" min="0" max="20" value="${v('repeats')}" placeholder="${inherit.repeats ?? ''}" style="width:80px"></div>
    <div><label>Pausa (ms)</label><input id="tx-gap" type="number" min="0" max="5000" value="${v('gap')}" placeholder="${inherit.gap ?? ''}" style="width:90px"></div></div>
    <div class="mut">Vuoto = eredita dal telecomando / dal protocollo.</div>`;
}
function readTx() {
  const n = id => { const x = $('#' + id); return x && x.value !== '' ? Number(x.value) : 0; };
  const tx = {duration: n('tx-duration'), interval: n('tx-interval'), repeats: n('tx-repeats'), gap: n('tx-gap')};
  const st = $('#tx-strategy'); if (st) tx.strategy = st.value;
  const ii = $('#tx-inc'); if (ii) tx.inc_index = ii.value === '' ? -1 : Number(ii.value);
  return tx;
}

// ---------------------------------------------------------------- modifica telecomando
function editRemote(rid) {
  const r = findRemote(rid);
  openModal(`<h3>Telecomando ${esc(r.name)}</h3>
    <label>Nome</label><input id="r-name" value="${esc(r.name)}" style="width:100%">
    ${r.protocol === 'raw' ? `
      <label>Indirizzo sorgente</label><input id="r-addr" class="mono" value="${esc(r.address || '')}">
      <select id="r-atype"><option value="random" ${r.addr_type !== 'public' ? 'selected' : ''}>random</option>
        <option value="public" ${r.addr_type === 'public' ? 'selected' : ''}>public</option></select>
      <label class="row"><input type="checkbox" id="r-clone" ${r.clone_addr ? 'checked' : ''}> trasmetti con l'indirizzo del telecomando originale</label>
      <label>Company ID (filtro in ricezione, vuoto = nessuno)</label><input id="r-company" class="mono" value="${esc(r.params.company || '')}" style="width:90px">
      <label>Filtro ID (facoltativo): inizio del payload in hex, solo se due telecomandi diversi hanno lo stesso indirizzo</label>
      <input id="r-idp" class="mono" value="${esc(r.params.id_prefix || '')}" style="width:150px" placeholder="0055ABA100">`
    : (typeof fanlampRemoteFields === 'function' ? fanlampRemoteFields(r) : '')}
    <h4>Parametri di trasmissione predefiniti</h4>${txFields(r.tx, txDefaults(Object.assign({}, r, {tx: {}})))}
    <div class="row" style="margin-top:12px"><button onclick="saveRemote(${rid})">Salva</button>
      <button class="sec" onclick="closeModal()">Annulla</button><span class="grow"></span>
      <button class="dang" onclick="deleteRemote(${rid})">Elimina</button></div>`);
}
async function saveRemote(rid) {
  const r = findRemote(rid);
  const body = {id: rid, name: $('#r-name').value.trim(), tx: readTx()};
  if (r.protocol === 'raw') {
    body.address = $('#r-addr').value.trim(); body.addr_type = $('#r-atype').value;
    body.clone_addr = $('#r-clone').checked; body.params = {company: $('#r-company').value.trim(), id_prefix: $('#r-idp').value.trim()};
  } else if (typeof fanlampReadRemote === 'function') Object.assign(body, fanlampReadRemote());
  try { await api('/api/remote/save', {body}); toast('Salvato'); closeModal(); loadRemotes(true); }
  catch (e) { toast('Errore: ' + e.message); }
}
async function deleteRemote(rid) {
  const r = findRemote(rid);
  if (!confirm(`Eliminare il telecomando "${r.name}" e tutti i suoi pulsanti?`)) return;
  await api('/api/remote/delete', {body: {id: rid}});
  closeModal(); loadRemotes(true);
}
function newRemoteModal() {
  openModal(`<h3>Nuovo telecomando manuale (raw)</h3>
    <label>Nome</label><input id="n-name" style="width:100%" placeholder="Telecomando cucina">
    <label>Indirizzo sorgente</label><input id="n-addr" class="mono" placeholder="73:70:65:65:64:6D">
    <select id="n-atype"><option>random</option><option>public</option></select>
    <div class="row" style="margin-top:12px"><button onclick="createRemote()">Crea</button><button class="sec" onclick="closeModal()">Annulla</button></div>`);
}
async function createRemote() {
  try {
    await api('/api/remote/save', {body: {name: $('#n-name').value.trim(), protocol: 'raw', address: $('#n-addr').value.trim(), addr_type: $('#n-atype').value}});
    closeModal(); loadRemotes(true);
  } catch (e) { toast('Errore: ' + e.message); }
}

// ---------------------------------------------------------------- modifica pulsante
function editButton(rid, bid) {
  const r = findRemote(rid), b = r.buttons.find(x => x.id === bid);
  const raw = r.protocol === 'raw';
  openModal(`<h3>${esc(r.name)} / ${esc(b.name)}</h3>
    <label>Nome</label><input id="b-name" value="${esc(b.name)}" style="width:100%">
    ${raw ? `<label>Pacchetto (advertising completo, hex)</label><textarea id="b-adv" class="mono" rows="2" style="width:100%">${esc(b.data.adv || '')}</textarea>
      ${b.data.frames ? `<div class="mut">${b.data.frames.length} frame catturati: ${b.data.frames.map(f => '<code>' + esc(f) + '</code>').join(' ')}</div>` : ''}`
      : (typeof fanlampButtonFields === 'function' ? fanlampButtonFields(r, b) : '')}
    <h4>Trasmissione</h4>${txFields(b.tx, txDefaults(r))}
    ${raw ? `<div class="row"><div><label>Strategia</label><select id="tx-strategy">
        <option value="exact" ${b.tx.strategy !== 'increment' ? 'selected' : ''}>replay esatto</option>
        <option value="increment" ${b.tx.strategy === 'increment' ? 'selected' : ''}>replay con byte incrementato</option></select></div>
      <div><label>Indice byte da incrementare</label><input id="tx-inc" type="number" min="0" max="30" value="${b.tx.inc_index ?? ''}" style="width:80px"></div></div>` : ''}
    <div class="row" style="margin-top:12px"><button onclick="saveButton(${rid},${bid})">Salva</button>
      <button class="sec" onclick="pressBtn(${rid},${bid})">Prova</button>
      <button class="sec" onclick="closeModal();learnModal(${rid},${bid})">Ri-apprendi</button>
      <button class="sec" onclick="closeModal()">Chiudi</button><span class="grow"></span>
      <button class="dang" onclick="deleteButton(${rid},${bid})">Elimina</button></div>`);
}
async function saveButton(rid, bid) {
  const r = findRemote(rid);
  const body = {remote_id: rid, id: bid, name: $('#b-name').value.trim(), tx: readTx()};
  if (r.protocol === 'raw') body.data = {adv: $('#b-adv').value.trim()};
  else if (typeof fanlampReadButton === 'function') body.data = fanlampReadButton();
  try { await api('/api/button/save', {body}); toast('Salvato'); closeModal(); loadRemotes(true); }
  catch (e) { toast('Errore: ' + e.message); }
}
async function deleteButton(rid, bid) {
  if (!confirm('Eliminare il pulsante?')) return;
  await api('/api/button/delete', {body: {remote_id: rid, id: bid}});
  closeModal(); loadRemotes(true);
}

// ---------------------------------------------------------------- apprendimento
let learnTimer = null;
function learnModal(rid, bid) {
  const r = findRemote(rid), b = bid ? r.buttons.find(x => x.id === bid) : null;
  openModal(`<h3>${b ? 'Ri-apprendi "' + esc(b.name) + '"' : 'Aggiungi pulsante'} — ${esc(r.name)}</h3>
    ${b ? '' : `<label>Nome del pulsante</label><input id="l-name" style="width:100%" placeholder="es. on, off, luminosità su">`}
    <div id="l-box" class="learnbox" style="margin-top:10px">Premi <b>Avvia</b>, poi premi il tasto sul telecomando fisico.</div>
    <div class="row" style="margin-top:12px"><button id="l-start" onclick="learnStart(${rid},${bid})">Avvia</button>
      <button class="sec" onclick="learnClose()">Chiudi</button></div>`);
  state.onClose = () => { clearInterval(learnTimer); api('/api/learn/cancel', {body: {}}).catch(() => {}); };
  const n = $('#l-name'); if (n) { n.focus(); n.onkeydown = e => { if (e.key === 'Enter') learnStart(rid, bid); }; }
}
function learnClose() { closeModal(); loadRemotes(true); }
async function learnStart(rid, bid) {
  const n = $('#l-name');
  const name = n ? n.value.trim() : '';
  if (!bid && !name) { toast('Scrivi il nome del pulsante'); return; }
  try { await api('/api/learn/start', {body: {remote_id: rid, button_id: bid, name}}); }
  catch (e) { toast('Errore: ' + e.message); return; }
  $('#l-start').disabled = true;
  clearInterval(learnTimer);
  learnTimer = setInterval(() => learnPoll(rid), 300);
}
async function learnPoll(rid) {
  let s; try { s = await api('/api/learn/status'); } catch (e) { return; }
  const box = $('#l-box'); if (!box) { clearInterval(learnTimer); return; }
  if (s.phase === 'waiting') box.innerHTML = `⏳ <b>Premi ora il tasto</b> sul telecomando… (${Math.ceil(s.remaining_ms / 1000)} s)`;
  else if (s.phase === 'capturing') box.innerHTML = `📡 Ricezione… ${s.packets} pacchetti`;
  else {
    clearInterval(learnTimer);
    $('#l-start').disabled = false;
    if (s.phase === 'done') {
      box.innerHTML = `✅ Pulsante <b>${esc(s.name || '')}</b> salvato.<br><span class="mut">${esc(s.message)}</span>
        ${s.decoded ? `<div>Comando: <code>${esc(s.decoded)}</code></div>` : ''}
        ${(s.frames || []).map(f => `<div><code>${esc(f)}</code></div>`).join('')}
        <div class="row" style="justify-content:center;margin-top:8px"><button onclick="pressBtn(${rid},${s.button_id})">Prova</button></div>`;
      $('#l-start').textContent = 'Apprendi un altro';
      const n = $('#l-name'); if (n) n.value = '';
      remSig = '';
    } else {
      box.innerHTML = `⚠️ ${esc(s.message || s.phase)}. Riprova.`;
    }
  }
}

// ---------------------------------------------------------------- dalla scheda Rilevati
function detectedActions(x) {
  if (x.saved_remote) {
    const r = findRemote(x.saved_remote);
    return `<div class="row" style="margin-top:6px"><span class="mut">Salvato come <b>${esc(r ? r.name : '#' + x.saved_remote)}</b></span></div>`;
  }
  return `<div class="row" style="margin-top:6px"><button class="small" onclick="saveDetected('${esc(x.key)}')">Salva come telecomando…</button></div>`;
}
async function saveDetected(key) {
  const name = prompt('Nome del telecomando (es. "Telecomando salotto")');
  if (!name) return;
  try {
    await api('/api/remote/save', {body: {key, name: name.trim()}});
    toast('Telecomando salvato. Ora aggiungi i pulsanti.');
    await loadRemotes(true);
    showTab('remotes');
  } catch (e) { toast('Errore: ' + e.message); }
}

loaders.remotes = loadRemotes;
// i rilevati hanno bisogno dei nomi dei telecomandi salvati
const _loadDetected = loaders.detected;
loaders.detected = async () => { if (!remotes.length) await loadRemotes().catch(() => {}); return _loadDetected(); };
