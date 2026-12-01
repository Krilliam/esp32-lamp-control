# esp32-lamp-control — hub telecomandi BLE per plafoniere

Firmware ESP-IDF (C++17, NimBLE) per ESP32 che:

* rileva via BLE i telecomandi delle plafoniere e li mostra in una pagina web (`http://lampade.local`);
* salva telecomandi e pulsanti con un nome, apprende i pulsanti premendo il tasto fisico e li ritrasmette;
* espone `POST/GET /api/press` per premere un pulsante per nome (per domotica, script, ecc.);
* si fa comandare da **Alexa in locale** (si presenta come un bridge Philips Hue, funziona con Echo Dot 3a gen);
* supporta il protocollo **raw** (apprendi e ripeti, con clonazione dell'indirizzo sorgente) e
  **fanlamp** (FanLamp Pro / LampSmart Pro, porting dei codec di ha-ble-adv).

Piano e architettura: [docs/PIANO.md](docs/PIANO.md) · Cosa testare dopo ogni fase: [docs/TEST.md](docs/TEST.md) ·
API: [docs/API.md](docs/API.md)

## Piattaforme

| Piattaforma | Cartella | Note |
|---|---|---|
| ESP32 classico (WROOM) | questa radice (`platformio.ini`) | firmware ESP-IDF, OTA, captive portal |
| ESP32-S3 N16R8 | env `esp32-s3-n16r8` | per una futura fase Matter sul microcontrollore |
| **Banana Pi BPI-M2 Zero** | [banana-pi-m2-zero/](banana-pi-m2-zero/README.md) | Linux, + bridge Matter per Google Home |
| **Raspberry Pi Zero 2 W** | [raspberry-pi-zero-2w/](raspberry-pi-zero-2w/README.md) | Linux, + bridge Matter per Google Home |

Le versioni Linux riusano lo stesso codice (`components/protocols`, `components/hub`, `components/alexa`): vedi
[linux/README.md](linux/README.md).

## Compilazione e caricamento (PlatformIO)

```bash
pio run -e esp32dev                 # compila
pio run -e esp32dev -t upload       # carica il firmware
pio run -e esp32dev -t uploadfs     # carica la pagina web (cartella data/) in LittleFS
pio device monitor                  # log seriale a 115200
```

Al primo avvio l'ESP32 apre la rete **Lampade-Setup-XXXX**: collegati e apri `http://192.168.4.1/setup`
(il telefono di solito apre la pagina da solo) per inserire la rete di casa.

Lo stesso albero si compila anche con ESP-IDF 5.4 puro: `idf.py set-target esp32 && idf.py build`.

## Funzioni

| Scheda | Cosa fa |
|---|---|
| Telecomandi | pulsanti da premere; modalità *modifica* per rinominare, riordinare, ri-apprendere, eliminare, parametri di trasmissione; abbinamento FanLamp |
| Rilevati | telecomandi visti via BLE (indirizzo, payload, RSSI, pressioni); "Salva come telecomando" |
| Alexa | lampadine virtuali per gli Echo (bridge Philips Hue emulato, tutto in locale): accendi/spegni/luminosità |
| Diagnostica | byte che cambiano tra pulsanti e tra pressioni, replay esatto / con byte incrementato |
| Impostazioni | token API, scansione, MAC BT pubblico, backup JSON, OTA firmware e pagina |
| Log / Stato | log in tempo reale, memoria, Wi-Fi, BLE |

## Test su PC

```bash
make -C test/host     # slug/ricerca nomi, parser AD, codec FanLamp sui 144 vettori di ha-ble-adv
```

## Crediti

Il codec FanLamp Pro / LampSmart Pro (`components/protocols/src/fanlamp.cpp`) è un porting di
[NicoIIT/ha-ble-adv](https://github.com/NicoIIT/ha-ble-adv) (`custom_components/ble_adv/codecs/fanlamp.py`,
`utils.py`, `models.py`, `__init__.py`; il codec `remote_v4` dei telecomandi generici tipo GM-2.4G da `remotes.py`) con riscontro su
[NicoIIT/esphome-components](https://github.com/NicoIIT/esphome-components) (`components/ble_adv_handler/fanlamp_pro.cpp`).
I vettori di test in `test/host/fanlamp_vectors.h` sono generati da `tests/codecs/test_fanlamp.py` di ha-ble-adv.
