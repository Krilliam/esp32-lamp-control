'use strict';
// Scheda "Alexa": lampadine virtuali (bridge Hue emulato) collegate ai pulsanti dei telecomandi.
let axCfg = {enabled: false, devices: []};

async function loadAlexa() {
  if (state.axLoaded) return;  // non sovrascrivere mentre si modifica
  await loadRemotes(true);
  axCfg = await api('/api/alexa');
  state.axLoaded = true;
  $('#ax-en').checked = axCfg.enabled;
  axRender();
  // Bridge Matter (solo versione Linux con il servizio lamp-hub-matter)
  try {
    const m = await api('/api/matter');
    $('#mt-card').classList.remove('hidden');
    $('#mt-info').innerHTML = `<div>Le stesse lampadine sono esposte anche via <b>Matter</b> (${m.devices} luci).
      ${m.commissioned ? '✅ Bridge già abbinato.' : 'Da abbinare.'}</div>
      <div>Codice di abbinamento: <b class="mono" style="font-size:1.2em">${esc(m.manualPairingCode)}</b></div>
      <div class="mut">App Google Home → + → Dispositivo → Nuovo dispositivo → Matter → "Configura senza QR code" e inserisci il codice.
      Payload QR: <code>${esc(m.qrPairingCode)}</code>. Dopo aver salvato modifiche alle lampadine il bridge si riavvia da solo (~10 s).</div>`;
  } catch (e) { $('#mt-card').classList.add('hidden'); }
}

function axBtnSelect(dev, field, label) {
  const r = findRemote(dev.remote_id);
  const opts = (r ? r.buttons : []).map(b => `<option value="${b.id}" ${dev[field] === b.id ? 'selected' : ''}>${esc(b.name)}</option>`).join('');
  return `<div><label>${label}</label><select data-f="${field}"><option value="0">—</option>${opts}</select></div>`;
}

function axRender() {
  $('#ax-list').innerHTML = axCfg.devices.map((d, i) => `<div class="card" data-i="${i}">
    <div class="row"><div class="grow"><label>Nome (Alexa / Google)</label><input data-f="name" value="${esc(d.name)}" style="width:100%" placeholder="Luce salotto"></div>
      <div><label>Telecomando</label><select data-f="remote_id"><option value="0">—</option>${remotes.map(r =>
        `<option value="${r.id}" ${d.remote_id === r.id ? 'selected' : ''}>${esc(r.name)}</option>`).join('')}</select></div></div>
    <div class="row">${axBtnSelect(d, 'on', 'accendi')}${axBtnSelect(d, 'off', 'spegni')}${axBtnSelect(d, 'up', 'luminosità su')}${axBtnSelect(d, 'down', 'luminosità giù')}
      <span class="grow"></span><button class="dang small" onclick="axDel(${i})" style="align-self:flex-end">Rimuovi</button></div></div>`).join('')
    || '<div class="card mut">Nessun dispositivo Alexa.</div>';
  document.querySelectorAll('#ax-list [data-f]').forEach(el => el.onchange = () => {
    const i = Number(el.closest('[data-i]').dataset.i), f = el.dataset.f;
    axCfg.devices[i][f] = f === 'name' ? el.value : Number(el.value);
    if (f === 'remote_id') { Object.assign(axCfg.devices[i], {on: 0, off: 0, up: 0, down: 0}); axRender(); }
  });
}
function axAdd() { axCfg.devices.push({id: 0, name: '', remote_id: remotes[0] ? remotes[0].id : 0, on: 0, off: 0, up: 0, down: 0}); axRender(); }
function axDel(i) { axCfg.devices.splice(i, 1); axRender(); }

// Proposta automatica: un dispositivo per telecomando, riconoscendo i pulsanti dal nome
function axAuto() {
  const pick = (r, re) => { const b = r.buttons.find(x => re.test(x.slug)); return b ? b.id : 0; };
  let n = 0;
  remotes.forEach(r => {
    if (axCfg.devices.some(d => d.remote_id === r.id)) return;
    const on = pick(r, /^(on|accendi|acceso|luce-on|power|accensione)$/) || pick(r, /(^|-)on($|-)/);
    if (!on) return;
    axCfg.devices.push({id: 0, name: r.name.replace(/^telecomando\s+/i, ''), remote_id: r.id, on,
      off: pick(r, /^(off|spegni|spento|luce-off)$/) || pick(r, /(^|-)off($|-)/),
      up: pick(r, /(luminosita-su|lum-su|luminosita-piu|piu|su)$/), down: pick(r, /(luminosita-giu|lum-giu|luminosita-meno|meno|giu)$/)});
    n++;
  });
  axRender();
  toast(n ? `Aggiunti ${n} dispositivi: controlla e premi Salva` : 'Nessun telecomando con un pulsante "on" da aggiungere');
}

async function axSave() {
  axCfg.enabled = $('#ax-en').checked;
  try { axCfg = await api('/api/alexa', {body: axCfg}); axRender(); toast('Salvato. Ora: "Alexa, cerca dispositivi"', 4000); }
  catch (e) { toast('Errore: ' + e.message, 4000); }
}
loaders.alexa = loadAlexa;
const _showTab3 = showTab;
showTab = t => { if (t === 'alexa') state.axLoaded = false; _showTab3(t); };
