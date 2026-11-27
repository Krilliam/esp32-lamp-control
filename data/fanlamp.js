'use strict';
// Estensioni della pagina per il protocollo FanLamp (FanLamp Pro / LampSmart Pro)
let flInfo = null;
const hex2 = n => '0x' + Number(n || 0).toString(16).toUpperCase().padStart(2, '0');
const parseNum = s => { s = String(s).trim(); return s === '' ? 0 : (s.toLowerCase().startsWith('0x') ? parseInt(s, 16) : parseInt(s, 10)) & 0xFF; };
async function flLoadInfo(rid) { flInfo = await api('/api/fanlamp/info' + (rid ? '?remote_id=' + rid : '')); return flInfo; }

function remotesFooter() {
  return `<div class="card"><div class="row"><b class="grow">Lampade FanLamp Pro / LampSmart Pro</b>
    <button class="sec" onclick="flNewModal()">+ Abbina l'ESP32 come nuovo telecomando</button></div>
    <div class="mut">In alternativa salva dalla scheda Rilevati il telecomando fisico (o l'app del telefono) FanLamp: l'ESP32 lo emula.</div></div>`;
}

function extraRemoteButtons(r) {
  if (r.protocol !== 'fanlamp') return '';
  return `<button class="sec press" onclick="flPresetsModal(${r.id})">+ comando predefinito</button>`;
}

async function flNewModal() {
  const info = await flLoadInfo(0);
  const opts = info.variants.filter(v => v.encodable).map(v => `<option value="${esc(v.name)}" ${v.name === 'fanlamp_pro_v3' ? 'selected' : ''}>${esc(v.label)} — ${esc(v.name)}</option>`).join('');
  openModal(`<h3>Nuovo telecomando FanLamp (abbinamento)</h3>
    <label>Nome</label><input id="fl-name" style="width:100%" placeholder="Plafoniera camera">
    <label>Variante del protocollo</label><select id="fl-var" style="width:100%">${opts}</select>
    <div class="mut">Se la lampada si abbina con l'app "FanLamp Pro" prova nell'ordine: v3, v2, v1. Per "LampSmart Pro": lampsmart v3, v2, v1.</div>
    <label>Indice (gruppo)</label><input id="fl-idx" type="number" min="0" max="255" value="0" style="width:90px">
    <div class="row" style="margin-top:12px"><button onclick="flCreate()">Crea</button><button class="sec" onclick="closeModal()">Annulla</button></div>`);
}
async function flCreate() {
  try {
    const r = await api('/api/fanlamp/create', {body: {name: $('#fl-name').value.trim(), variant: $('#fl-var').value, index: Number($('#fl-idx').value)}});
    closeModal(); await loadRemotes(true);
    openModal(`<h3>Abbinamento</h3><ol>
      <li>Spegni la lampada dall'interruttore a muro, attendi 5 s e riaccendila.</li>
      <li>Entro 5 secondi premi <b>Abbina</b> qui sotto (trasmette per 3 s).</li>
      <li>La lampada di solito lampeggia per confermare. Poi prova <b>on</b> / <b>off</b>.</li></ol>
      <div class="mut">Se non funziona, elimina il telecomando e ricrealo con un'altra variante (v2, v1).</div>
      <div class="row" style="margin-top:12px"><button onclick="flPair(${r.id})">Abbina</button>
        <button class="sec" onclick="flTry(${r.id},'on')">on</button><button class="sec" onclick="flTry(${r.id},'off')">off</button>
        <button class="sec" onclick="closeModal()">Chiudi</button></div>`);
  } catch (e) { toast('Errore: ' + e.message); }
}
async function flTry(rid, slug) { const r = findRemote(rid); const b = r && r.buttons.find(x => x.slug === slug); if (b) pressBtn(rid, b.id); }
async function flPair(rid) { await flTry(rid, 'abbina'); toast('Abbinamento in corso (3 s)…', 3000); }

async function flPresetsModal(rid) {
  const info = await flLoadInfo(rid);
  const r = findRemote(rid);
  openModal(`<h3>Comandi predefiniti — ${esc(r.name)}</h3>
    <div class="mut">Aggiunge un pulsante con il comando FanLamp scelto (senza bisogno del telecomando fisico).</div>
    <table>${(info.presets || []).map((p, i) => `<tr><td>${esc(p.name)}</td><td class="mut">${esc(p.cmd_name)} ${hex2(p.data.cmd)}</td>
      <td><button class="small" onclick="flAddPreset(${rid},${i})">Aggiungi</button></td></tr>`).join('')}</table>
    <h4>Comando personalizzato</h4>${flCmdFields({cmd: 0x10, param: 0, args: [0, 0, 0, 0]})}
    <label>Nome</label><input id="flc-name" style="width:100%">
    <div class="row" style="margin-top:12px"><button onclick="flAddCustom(${rid})">Aggiungi personalizzato</button><button class="sec" onclick="closeModal()">Chiudi</button></div>`);
}
async function flAddPreset(rid, i) {
  const p = flInfo.presets[i];
  const r = findRemote(rid);
  let name = p.name; if (r.buttons.some(b => b.slug === p.slug)) name = prompt('Esiste già un pulsante con questo nome. Nuovo nome:', p.name + ' 2'); if (!name) return;
  try { await api('/api/button/save', {body: {remote_id: rid, name, data: p.data, tx: p.tx}}); toast('Aggiunto "' + name + '"'); await loadRemotes(true); }
  catch (e) { toast('Errore: ' + e.message); }
}
async function flAddCustom(rid) {
  const name = $('#flc-name').value.trim(); if (!name) { toast('Scrivi il nome'); return; }
  try { await api('/api/button/save', {body: {remote_id: rid, name, data: fanlampReadButton()}}); toast('Aggiunto'); closeModal(); loadRemotes(true); }
  catch (e) { toast('Errore: ' + e.message); }
}

function flCmdFields(d) {
  const a = d.args || [0, 0, 0, 0];
  return `<div class="row">
    <div><label>cmd</label><input id="flb-cmd" class="mono" value="${hex2(d.cmd)}" style="width:70px"></div>
    <div><label>param</label><input id="flb-param" class="mono" value="${hex2(d.param)}" style="width:70px"></div>
    ${[0, 1, 2, 3].map(i => `<div><label>arg${i}</label><input id="flb-a${i}" class="mono" value="${a[i] || 0}" style="width:60px"></div>`).join('')}</div>
    <div class="mut">0x10 on · 0x11 off · 0x12/0x13 luce 2 · 0x21 freddo/caldo (v1: param=modo, arg0=freddo, arg1=caldo;
      v2/v3: arg0=modo, arg1=freddo, arg2=caldo; 0-255) · 0x23 notte · 0x28 abbina · 0x45 dissocia · 0x6F tutto off</div>`;
}
function fanlampButtonFields(r, b) { return `<h4>Comando FanLamp</h4>${flCmdFields(b.data)}`; }
function fanlampReadButton() {
  return {cmd: parseNum($('#flb-cmd').value), param: parseNum($('#flb-param').value),
    args: [0, 1, 2, 3].map(i => parseNum($('#flb-a' + i).value))};
}
function fanlampRemoteFields(r) {
  return `<div class="mut">${r.params.virtual ? 'Telecomando virtuale (abbinato dall\'ESP32).' : 'Emulazione di un telecomando/app esistente.'}</div>
    <div class="row"><div><label>Variante</label><input id="flr-codec" class="mono" value="${esc(r.params.codec)}" style="width:190px"></div>
    <div><label>ID</label><input id="flr-id" class="mono" value="${esc(r.params.id)}" style="width:120px"></div>
    <div><label>Indice</label><input id="flr-idx" type="number" min="0" max="255" value="${r.params.index}" style="width:70px"></div></div>
    <label class="row"><input type="checkbox" id="r-clone" ${r.clone_addr ? 'checked' : ''} ${r.address ? '' : 'disabled'}> trasmetti con l'indirizzo del dispositivo originale (di norma non serve)</label>`;
}
function fanlampReadRemote() {
  return {params: {codec: $('#flr-codec').value.trim(), id: $('#flr-id').value.trim(), index: Number($('#flr-idx').value)}, clone_addr: $('#r-clone').checked};
}
