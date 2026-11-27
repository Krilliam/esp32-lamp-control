# Piano e architettura — Hub telecomandi BLE per plafoniere

## 1. Scelta del framework: **ESP-IDF puro (v5.4, C++17)**, build con PlatformIO

| Criterio | ESP-IDF puro | ESP-IDF + Arduino come componente |
|---|---|---|
| esp-matter (fase futura su S3) | supportato nativamente (esp-matter 1.4 → IDF 5.4.x) | Arduino-esp32 3.x vincola una versione IDF precisa, esp-matter un'altra: conflitti di versione frequenti |
| BLE "a basso livello" (indirizzo sorgente arbitrario, advertising raw, scan passivo) | accesso diretto a NimBLE e all'HCI | le librerie Arduino BLE nascondono proprio ciò che ci serve |
| Web server, OTA, mDNS, NVS, LittleFS | tutti componenti ufficiali IDF | equivalenti, ma con un livello in più |
| RAM/flash su ESP32 classico (Wi-Fi + BLE + HTTP) | minimo | Arduino aggiunge ~100-200 KB di flash e task in più |
| Build | `pio run` **e** `idf.py build` sullo stesso albero | idem, ma più fragile |

Motivazione in breve: tutto quello che Arduino ci darebbe esiste già in IDF, mentre il punto critico del
progetto (trasmettere advertising con l'indirizzo `73:70:65:65:64:6D`, che non è un "static random")
richiede di parlare direttamente con lo stack BLE. Il progetto è un normale progetto CMake ESP-IDF
(`CMakeLists.txt` + `main/` + `components/`): PlatformIO lo compila con `framework = espidf`, e per la
fase Matter si potrà usare `idf.py` + esp-matter **sullo stesso albero** senza spostare file.

Stack BLE: **NimBLE** (più leggero di Bluedroid ed è lo stack che esp-matter usa per il commissioning
BLE: in fase Matter il backend radio resta lo stesso).

## 2. Struttura del progetto

```
platformio.ini            env esp32dev (WROOM 4MB) + env esp32-s3-n16r8 (pronto per la fase Matter)
CMakeLists.txt            progetto ESP-IDF (usabile anche con idf.py)
sdkconfig.defaults        NimBLE, coex Wi-Fi/BLE, HTTP, partizioni...
sdkconfig.defaults.esp32s3 PSRAM octal, flash 16MB
partitions.csv            nvs 64K | otadata | ota_0 | ota_1 | littlefs (pagina web)
partitions_16MB.csv       per S3 N16R8
main/main.cpp             solo "cablaggio": crea gli oggetti e li collega
components/
  protocols/   PURO C++ (nessuna dipendenza ESP): codec fanlamp (porting ha-ble-adv), parser AD,
               utilità hex/slug. Testabile su PC (test/host).
  hub/         logica applicativa indipendente dall'hardware: modello dati, registro telecomandi,
               driver di protocollo (interfaccia ProtocolDriver: raw, fanlamp), apprendimento,
               rilevamento, ultimo pulsante premuto, servizio "press". Parla con la radio solo
               attraverso l'interfaccia IRadio e con la memoria tramite IKeyValueStore.
  ble_radio/   implementazione IRadio con NimBLE: scansione passiva + trasmissione raffiche
               con indirizzo sorgente arbitrario (HCI LE Set Random Address diretto).
  platform/    NVS store, log su seriale + buffer circolare, Wi-Fi + captive portal + mDNS, LittleFS, OTA.
  webui/       server HTTP: file statici da LittleFS, API REST, /api/press, token.
data/          pagina web (index.html, app.js, style.css) → `pio run -t uploadfs`
test/host/     test unitari su PC dei codec (vettori presi dai test di ha-ble-adv)
```

Regola di dipendenza: `protocols` ← `hub` ← (`ble_radio`, `platform`, `webui`) ← `main`.
L'`hub` non include mai header NimBLE/HTTP. In fase Matter si aggiungerà un componente `matter_bridge`
che usa solo l'API pubblica di `hub::Hub` (elenco telecomandi, `press()`, eventi "pulsante premuto").

## 3. Modello dati (NVS, namespace `hub`)

Ogni telecomando è un blob JSON separato (`r<id>`), più una chiave `order` con l'ordine.
Separato da LittleFS: ricaricare la pagina web (`uploadfs`) non cancella la configurazione.

```jsonc
// Telecomando
{ "id": 3, "name": "Telecomando salotto", "slug": "telecomando-salotto",
  "protocol": "raw" | "fanlamp",
  "address": "73:70:65:65:64:6D", "addr_type": "random" | "public",
  "params": { /* raw: {"company":"FFF0"}; fanlamp: {"codec":"fanlamp_pro_v3","id":"0x1234ABCD","index":0} */ },
  "tx": { "duration": 400, "interval": 20, "repeats": 1, "gap": 100 },   // default per i pulsanti
  "buttons": [
    { "id": 1, "name": "on", "slug": "on",
      "data": { /* raw: {"adv":"02011A0BFFF0FF0055ABA1000B5F0B", "frames":[...]} ;
                   fanlamp: {"cmd":16,"param":0,"args":[0,0,0,0]} */ },
      "tx": { "duration": 400, "interval": 20, "repeats": 1, "gap": 100,
              "strategy": "exact" | "increment", "inc_index": 14 } } ] }
```

## 4. Flussi principali

* **Scansione** (NimBLE, passiva, continua) → coda → task `hub`: ogni pacchetto viene offerto ai driver
  (`fanlamp` prova tutti i codec, `raw` accetta advertising non connettibili con manufacturer data).
  Risultato: lista "rilevati", apprendimento, ultimo pulsante premuto per ogni telecomando salvato.
* **Apprendimento**: "aggiungi pulsante" → la pagina chiama `/api/learn/start` → l'hub aspetta la prima
  raffica *nuova* dal telecomando (stesso indirizzo per raw, stesso id/indice per fanlamp), ne misura
  la durata, raccoglie i frame distinti, salva il pulsante.
* **Trasmissione**: `Hub::press()` → driver → `TxPlan` (frame, indirizzo, tempi) → coda TX a un posto
  (se occupata → 409) → `ble_radio`: stop scan, imposta indirizzo, advertising non connettibile per la
  durata, ripete, riprende la scansione.
* **FanLamp**: porting fedele dei codec `fanlamp_pro` v1/v2/v3 (+ varianti telecomando e LampSmart).
  "Abbina" invia il comando 0x28 per alcuni secondi con un id generato a caso.

## 5. Fasi

1. Scansione BLE + pagina "rilevati" (con Wi-Fi/captive portal/mDNS/log minimi per poterla vedere).
2. Salvataggio telecomandi/pulsanti, apprendimento, trasmissione raw con indirizzo clonato.
3. `/api/press` (POST/GET), `/api/remotes`, ricerca per nome/slug senza accenti, token.
4. Driver fanlamp (riconoscimento, apprendimento come comando, abbinamento, pulsanti predefiniti).
5. Diagnostica byte, strategie alternative, OTA firmware+pagina, export/import, rifiniture.

Le istruzioni di test dopo ogni fase sono in `docs/TEST.md`.

## 6. Verso Matter (ESP32-S3 N16R8)

Già pronto:

* `pio run -e esp32-s3-n16r8` (o `idf.py set-target esp32s3 && idf.py build`) compila lo stesso firmware
  per l'S3 con PSRAM octal e partizioni da 16 MB (`partitions_16MB.csv`, con spazio per `fctry`).
* L'hub espone tutto ciò che serve a un bridge: `Hub::remotes_json()`, `Hub::press()`/`press_by_name()` e
  `Hub::add_press_listener()` (notifica ogni pressione, anche dal telecomando fisico → stato).
* Stack BLE: NimBLE, lo stesso usato da esp-matter per il commissioning.

Passi previsti:

1. Aggiungere esp-matter come dipendenza (`idf_component.yml` o `EXTRA_COMPONENT_DIRS`), build con `idf.py`.
2. Nuovo componente `components/matter_bridge`: un endpoint "Aggregator" + un endpoint per telecomando
   (On/Off Light o Extended Color Light) che chiama `hub.press()` e aggiorna gli attributi dai press listener.
3. Coordinare la radio: durante il commissioning BLE di Matter mettere in pausa la scansione/trasmissione
   (il backend `ble_radio` andrà condiviso con lo stack CHIP invece di inizializzare NimBLE da solo).
