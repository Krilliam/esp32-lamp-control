'use strict';
// Scheda "Impostazioni"
let settingsLoaded = false;
async function loadSettings() {
  if (settingsLoaded) return;  // non sovrascrivere i campi mentre l'utente scrive
  const s = await api('/api/settings');
  settingsLoaded = true;
  $('#tok-st').innerHTML = s.token_set ? '🔒 Token impostato.' : '🔓 Nessun token: le API sono accessibili da tutta la rete locale.';
  $('#sc-int').value = s.scan_interval; $('#sc-win').value = s.scan_window;
  $('#bt-mac').value = s.bt_mac; $('#pub-addr').textContent = s.public_addr;
  if (typeof loadSettingsExtra === 'function') loadSettingsExtra();
}
async function saveToken() {
  const t = $('#tok-new').value.trim();
  if (!t && !confirm('Rimuovere la protezione con token?')) return;
  await api('/api/settings', {body: {token: t}});
  setToken(t); $('#tok-new').value = ''; settingsLoaded = false; loadSettings(); toast(t ? 'Token impostato' : 'Token rimosso');
}
async function saveScan() {
  await api('/api/settings', {body: {scan_interval: Number($('#sc-int').value), scan_window: Number($('#sc-win').value)}});
  toast('Scansione aggiornata');
}
async function saveMac() {
  const r = await api('/api/settings', {body: {bt_mac: $('#bt-mac').value.trim()}});
  if (r.reboot_required) { await api('/api/reboot', {body: {}}); toast('Riavvio in corso…', 5000); }
  else toast('Nessuna modifica');
}
async function reboot() { if (confirm('Riavviare?')) { await api('/api/reboot', {body: {}}); toast('Riavvio in corso…', 5000); } }
loaders.settings = () => loadSettings();
const _showTab = showTab;
showTab = t => { if (t === 'settings') settingsLoaded = false; _showTab(t); };
