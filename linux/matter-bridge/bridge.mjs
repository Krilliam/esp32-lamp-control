// Bridge Matter dell'hub telecomandi lampade (solo versione Linux: Banana Pi / Raspberry Pi).
//
// Espone come "luci Matter" le stesse lampadine configurate nella scheda "Alexa / Google" della pagina
// (nome + pulsanti accendi/spegni/luminosità). Google Home (Nest Mini/Audio/Hub), Alexa e Apple Home
// le comandano in rete locale; ogni comando diventa la pressione di un pulsante sull'hub
// (POST /api/button/test). Lo stato si aggiorna anche quando usi il telecomando fisico.
//
// Libreria: matter.js (https://github.com/project-chip/matter.js), licenza Apache-2.0.
import { Endpoint, Environment, ServerNode, VendorId } from "@matter/main";
import { BridgedDeviceBasicInformationServer } from "@matter/main/behaviors/bridged-device-basic-information";
import { DimmableLightDevice } from "@matter/main/devices/dimmable-light";
import { OnOffLightDevice } from "@matter/main/devices/on-off-light";
import { AggregatorEndpoint } from "@matter/main/endpoints/aggregator";
import { randomInt } from "node:crypto";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";

const HUB = process.env.HUB_URL ?? "http://127.0.0.1";
const SETTINGS_FILE = process.env.SETTINGS_FILE ?? "/var/lib/lamp-hub/settings.json";
const DATA = process.env.MATTER_DATA ?? "/var/lib/lamp-hub-matter";
const PAIRING_FILE = process.env.PAIRING_FILE ?? "/var/lib/lamp-hub/matter-pairing.json";
const PORT = Number(process.env.MATTER_PORT ?? 5540);

const log = (...a) => console.log(new Date().toISOString().slice(11, 19), ...a);
const sleep = ms => new Promise(r => setTimeout(r, ms));

// Token dell'hub: variabile HUB_TOKEN oppure letto dalle impostazioni dell'hub (riletto a ogni 401)
function readToken() {
  if (process.env.HUB_TOKEN) return process.env.HUB_TOKEN;
  try { return JSON.parse(readFileSync(SETTINGS_FILE, "utf8")).token ?? ""; } catch { return ""; }
}
let TOKEN = readToken();

async function hub(path, body) {
  const r = await hubOnce(path, body);
  return r;
}

async function hubOnce(path, body, retry = true) {
  const headers = { "Content-Type": "application/json" };
  if (TOKEN) headers.Authorization = "Bearer " + TOKEN;
  const r = await fetch(HUB + path, body === undefined ? { headers } : { method: "POST", headers, body: JSON.stringify(body) });
  const j = await r.json().catch(() => ({}));
  if (r.status === 401 && retry) { TOKEN = readToken(); return hubOnce(path, body, false); }
  if (!r.ok) throw Object.assign(new Error(j.error ?? `HTTP ${r.status}`), { status: r.status });
  return j;
}

// Codici di abbinamento casuali ma stabili (salvati nella cartella dati)
mkdirSync(DATA, { recursive: true });
let ids;
try { ids = JSON.parse(readFileSync(DATA + "/ids.json", "utf8")); } catch {
  const bad = [0, 11111111, 22222222, 33333333, 44444444, 55555555, 66666666, 77777777, 88888888, 99999999, 12345678, 87654321];
  let passcode; do { passcode = randomInt(1, 99999998); } while (bad.includes(passcode));
  ids = { passcode, discriminator: randomInt(0, 4095), serial: "lamphub-" + randomInt(1e6, 9e6) };
  writeFileSync(DATA + "/ids.json", JSON.stringify(ids));
}
Environment.default.vars.set("storage.path", DATA + "/storage");

// Attende l'hub e legge le lampadine configurate
let config;
for (;;) {
  try { config = await hub("/api/alexa"); break; } catch (e) { log("hub non raggiungibile:", e.message, "- riprovo"); await sleep(5000); }
}
const devices = config.devices ?? [];
const signature = JSON.stringify(devices.map(d => [d.id, d.name, d.remote_id, d.on, d.off, d.up, d.down]));
if (!devices.length) log("ATTENZIONE: nessuna lampadina configurata (pagina → scheda Alexa / Google)");

const server = await ServerNode.create({
  id: "lamp-hub-bridge",
  network: { port: PORT },
  commissioning: { passcode: ids.passcode, discriminator: ids.discriminator },
  productDescription: { name: "Hub lampade", deviceType: AggregatorEndpoint.deviceType },
  basicInformation: {
    vendorName: "Hub lampade", vendorId: VendorId(0xfff1), nodeLabel: "Hub lampade",
    productName: "Hub lampade", productLabel: "Hub lampade", productId: 0x8000,
    serialNumber: ids.serial, uniqueId: ids.serial,
  },
});
const aggregator = new Endpoint(AggregatorEndpoint, { id: "lampade" });
await server.add(aggregator);

const known = new Map();  // id -> {on, level}: ultimo stato noto (per distinguere i comandi dagli aggiornamenti)
const queue = [];
let running = false;

async function press(remoteId, buttonId, times = 1) {
  queue.push({ remoteId, buttonId, times });
  if (running) return;
  running = true;
  while (queue.length) {
    const a = queue.shift();
    for (let i = 0; i < a.times; i++) {
      for (let t = 0; t < 80; t++) {  // fino a 8 s se l'hub sta già trasmettendo (409)
        try { await hub("/api/button/test", { remote_id: a.remoteId, id: a.buttonId, source: "matter" }); break; }
        catch (e) { if (e.status !== 409) { log("pressione fallita:", e.message); break; } await sleep(100); }
      }
      await sleep(150);
    }
  }
  running = false;
}

const endpoints = new Map();
for (const d of devices) {
  const dimmable = !!(d.up || d.down);
  const info = {
    nodeLabel: d.name.slice(0, 32), productName: "Lampada", productLabel: d.name.slice(0, 64),
    serialNumber: `${ids.serial}-${d.id}`, uniqueId: `${ids.serial}-${d.id}`, reachable: true,
  };
  const ep = dimmable
    ? new Endpoint(DimmableLightDevice.with(BridgedDeviceBasicInformationServer), {
        id: `luce-${d.id}`, bridgedDeviceBasicInformation: info, onOff: { onOff: !!d.state_on },
        levelControl: { currentLevel: Math.max(1, Math.min(254, d.state_bri ?? 254)) },
      })
    : new Endpoint(OnOffLightDevice.with(BridgedDeviceBasicInformationServer), {
        id: `luce-${d.id}`, bridgedDeviceBasicInformation: info, onOff: { onOff: !!d.state_on },
      });
  await aggregator.add(ep);
  endpoints.set(d.id, ep);
  known.set(d.id, { on: !!d.state_on, level: d.state_bri ?? 254 });
  const toggle = !d.off || d.off === d.on;

  ep.events.onOff.onOff$Changed.on(value => {
    const k = known.get(d.id);
    if (value === k.on) return;  // aggiornamento arrivato dall'hub, non un comando
    k.on = value;
    log(`'${d.name}' -> ${value ? "accendi" : "spegni"}`);
    press(d.remote_id, value ? d.on : (toggle ? d.on : d.off));
  });
  if (dimmable) {
    /** @type {any} */ (ep.events).levelControl.currentLevel$Changed.on(value => {
      const k = known.get(d.id);
      if (value === null || value === k.level) return;
      const delta = value - k.level;
      k.level = value;
      let steps = Math.min(10, Math.round(Math.abs(delta) / 25)) || 1;  // un passo ogni ~10%
      log(`'${d.name}' -> luminosità ${Math.round(value * 100 / 254)}% (${steps} passi)`);
      if (delta > 0 && d.up) press(d.remote_id, d.up, steps);
      if (delta < 0 && d.down) press(d.remote_id, d.down, steps);
    });
  }
}

// Sincronizzazione dello stato dall'hub (telecomando fisico, pagina web, Alexa)
setInterval(async () => {
  try {
    const c = await hub("/api/alexa");
    const sig = JSON.stringify((c.devices ?? []).map(d => [d.id, d.name, d.remote_id, d.on, d.off, d.up, d.down]));
    if (sig !== signature) { log("lampadine modificate nella pagina: riavvio del bridge"); process.exit(0); }
    for (const d of c.devices ?? []) {
      const ep = endpoints.get(d.id), k = known.get(d.id);
      if (!ep || !!d.state_on === k.on) continue;
      k.on = !!d.state_on;
      await ep.set({ onOff: { onOff: k.on } });
    }
  } catch (e) { /* hub temporaneamente non raggiungibile */ }
}, 3000);

await server.start();
const { qrPairingCode, manualPairingCode } = server.state.commissioning.pairingCodes;
const commissioned = server.state.commissioning.commissioned;
try { writeFileSync(PAIRING_FILE, JSON.stringify({ manualPairingCode, qrPairingCode, commissioned, devices: devices.length })); } catch {}
log(`Bridge Matter avviato con ${devices.length} luci. ${commissioned ? "Già abbinato." : "Da abbinare."}`);
log(`Codice di abbinamento: ${manualPairingCode}   QR: ${qrPairingCode}`);
