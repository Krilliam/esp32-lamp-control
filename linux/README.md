# Versione Linux (Banana Pi, Raspberry Pi, …)

La stessa applicazione del firmware ESP32, compilata come programma Linux. Fa tutto ciò che fa la versione ESP32
(pagina web, rilevati, apprendimento, raw e FanLamp, `/api/press`, diagnostica, backup, Alexa locale). In più c'è un
**bridge Matter opzionale**: con quello **Google Home / Nest** comanda le lampade senza comprare un ESP32-S3.

Istruzioni per scheda:

* [Banana Pi BPI-M2 Zero](../banana-pi-m2-zero/README.md)
* [Raspberry Pi Zero 2 W](../raspberry-pi-zero-2w/README.md)

## Architettura

```
                    ┌──────────────────────── lamp-hub (C++, servizio systemd) ───────────────────────┐
 chip Bluetooth ◄──►│ hci_radio (socket HCI "user channel")                                            │
   (hci0)           │      │  pacchetti ricevuti / trasmissioni                                         │
                    │      ▼                                                                            │
                    │ components/hub + components/protocols   ◄── STESSO codice del firmware ESP32     │
                    │ (telecomandi, apprendimento, raw, FanLamp, ricerca nomi, diagnostica)             │
                    │      ▲                         ▲                                                  │
                    │ web.cpp (cpp-httplib, porta 80)│ components/alexa/hue_core  ◄── STESSO codice      │
                    │  pagina data/ + /api/*         │  + SSDP UDP 1900 (Alexa, Echo Dot 3)              │
                    └──────▲─────────────────────────┴──────────────────────────────────────────────────┘
                           │ HTTP localhost (/api/alexa, /api/button/test)
                    ┌──────┴───────── lamp-hub-matter (Node.js + matter.js, opzionale) ─┐
                    │ bridge Matter: una "luce" per ogni lampadina della scheda           │◄──► Google Home / Nest,
                    │ "Alexa / Google"                                                    │     Alexa, Apple Home
                    └─────────────────────────────────────────────────────────────────────┘
```

Cosa cambia rispetto all'ESP32 (cartella `linux/src/`):

| ESP32 | Linux |
|---|---|
| NimBLE + HCI interno (`components/ble_radio`) | socket HCI in modalità *user channel*: accesso esclusivo al chip, nessun bluetoothd |
| NVS | file JSON in `/var/lib/lamp-hub/` (scrittura atomica) |
| esp_http_server | cpp-httplib (scaricato da CMake) |
| captive portal / OTA | Wi-Fi gestito dal sistema operativo; aggiornamento con `git pull` + `install.sh` |
| mDNS ESP-IDF | avahi-daemon (`http://lampade.local`) |
| FreeRTOS | thread C++ |

Il pulsante "Riavvia" della pagina riavvia solo il servizio. Il MAC pubblico forzato (Impostazioni) usa il comando
vendor `Write_BD_ADDR` dei chip Broadcom/Cypress: c'è sia sul Raspberry che sul Banana Pi (AP6212), ma va verificato.

### Differenze note della radio

* Alcuni controller Bluetooth applicano il minimo della specifica 4.x (100 ms) all'intervallo degli advertising
  non connettibili. Se succede, il log dice `il controller rifiuta intervalli < 100 ms ... uso 100 ms` e la raffica
  continua a 100 ms (l'ESP32 accetta 20 ms).
* Con il canale esclusivo, `bluetoothctl` e gli altri programmi Bluetooth non funzionano mentre l'hub è attivo.

## Compilazione manuale (sviluppo)

```bash
sudo apt install build-essential cmake git libcjson-dev
cmake -S linux -B linux/build -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build linux/build -j1
sudo systemctl disable --now bluetooth
sudo ./linux/build/lamp-hub --www data --data /tmp/lamp-hub --port 8080 --iface wlan0 --debug
```

Opzioni: `--data DIR` (configurazione), `--www DIR` (pagina), `--hci N`, `--port P`, `--iface IF`, `--board NOME`, `--debug`.

Bridge Matter a mano (Node.js >= 20):

```bash
cd linux/matter-bridge && npm install
sudo HUB_URL=http://127.0.0.1:8080 MATTER_DATA=/tmp/matter PAIRING_FILE=/tmp/lamp-hub/matter-pairing.json node bridge.mjs
```

## File installati

| Percorso | Contenuto |
|---|---|
| `/opt/lamp-hub/bin/lamp-hub` | programma |
| `/opt/lamp-hub/www/` | pagina web (copia di `data/`) |
| `/opt/lamp-hub/matter-bridge/`, `/opt/lamp-hub/node/` | bridge Matter e Node.js (solo con `--matter`) |
| `/var/lib/lamp-hub/` | telecomandi (`r*.json`), `settings.json`, `alexa.json`, `matter-pairing.json` |
| `/var/lib/lamp-hub-matter/` | identità e abbinamenti Matter (**non cancellarla** o dovrai riabbinare) |
| `/etc/systemd/system/lamp-hub*.service` | servizi |

Disinstallazione: `sudo ./linux/scripts/uninstall.sh` (aggiungi `--purge` per cancellare anche la configurazione).
