# esp32-lamp-control — hub telecomandi BLE per plafoniere

Firmware ESP-IDF (C++17, NimBLE) per ESP32 che:

* rileva via BLE i telecomandi delle plafoniere e li mostra in una pagina web (`http://lampade.local`);
* salva telecomandi e pulsanti con un nome, apprende i pulsanti premendo il tasto fisico e li ritrasmette;
* espone `POST/GET /api/press` per premere un pulsante per nome (per domotica, script, ecc.);
* supporta il protocollo **raw** (apprendi e ripeti, con clonazione dell'indirizzo sorgente) e
  **fanlamp** (FanLamp Pro / LampSmart Pro, porting dei codec di ha-ble-adv).

Piano e architettura: [docs/PIANO.md](docs/PIANO.md) · Cosa testare dopo ogni fase: [docs/TEST.md](docs/TEST.md) ·
API: [docs/API.md](docs/API.md)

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
