# Cosa testare dopo ogni fase

Comandi base (dalla cartella del progetto):

```bash
pio run -e esp32dev -t upload && pio run -e esp32dev -t uploadfs && pio device monitor
```

Per mandarmi i log: copia l'output di `pio device monitor` **dall'avvio** (premi RESET sulla scheda con il
monitor aperto) oppure usa la scheda **Log → Copia** nella pagina web.

---

## Fase 1 — Scansione BLE + pagina "Rilevati"

1. Flash di firmware **e** filesystem (`upload` + `uploadfs`).
2. Al primo avvio nel log seriale devi vedere:
   * `LittleFS montato su /www: ...`
   * `nessuna rete Wi-Fi configurata` e `captive portal attivo: collegati alla rete 'Lampade-Setup-XXXX'`
   * `BLE pronto. Indirizzo pubblico ..., random statico ...`
   * `scansione passiva avviata (intervallo 50 ms, finestra 30 ms)`
3. Con il telefono collegati a `Lampade-Setup-XXXX`: deve aprirsi la pagina Wi-Fi (altrimenti apri
   `http://192.168.4.1/setup`). Scegli la rete, inserisci la password, "Salva e connetti".
   Nel log: `connesso, IP 192.168.x.y` e `mDNS: http://lampade.local`.
4. Dal PC/telefono sulla rete di casa apri `http://lampade.local` (o l'IP). Scheda **Rilevati**.
5. Premi più volte **tasti diversi** del telecomando GM-2.4G vicino all'ESP32 (30-50 cm).
   * Deve comparire una scheda `nuovo telecomando rilevato` con indirizzo `73:70:65:65:64:6D`.
   * Verifica: tipo indirizzo (`public` o `random` — **mandamelo**, è importante per la fase 2),
     PDU (`ADV_NONCONN_IND` atteso), flags (atteso `0x1A`), company `FFF0`, payload di 8 byte.
   * Il contatore "pressioni" deve salire di 1 per ogni pressione; "pacchetti nell'ultima raffica" ti dice
     quanti pacchetti arrivano per pressione; "payload diversi" se il payload cambia *durante* la raffica.
6. Premi un tasto di un telecomando FanLamp (se ne hai uno fisico): per ora comparirà come "raw".
7. Spunta "tutti i dispositivi" per vedere anche gli altri dispositivi BLE (telefoni ecc.).

**Mandami**: lo screenshot (o il testo) della scheda del telecomando GM-2.4G dopo 3 pressioni dello
stesso tasto e dopo 1 pressione di 3 tasti diversi (annotando quale tasto), più il log dall'avvio.
Dalla scheda **Stato**: memoria libera e "pacchetti persi".

---

## Fase 2 — Telecomandi e pulsanti salvati, apprendimento, trasmissione raw

1. Flash firmware + filesystem (`upload` e `uploadfs`: la pagina è cambiata).
2. **Rilevati** → sulla scheda del GM-2.4G premi **Salva come telecomando…** → nome `Telecomando salotto`.
   Log: `salvato telecomando [1] 'Telecomando salotto' (raw 73:70:65:65:64:6D)`.
3. **Telecomandi** → **+ aggiungi pulsante** → nome `on` → **Avvia** → entro 20 s premi ON sul telecomando.
   Il riquadro deve diventare ✅ con "N pacchetti in X ms, K payload distinti" e i frame catturati.
   Log: `apprendimento avviato`, `apprendimento: raffica iniziata`, `pulsante 'on' appreso: ...`, `frame ...`.
   Ripeti per `off` e per gli altri tasti che ti interessano.
4. **Prova** (o tocca il pulsante): la lampada deve reagire. Nel log devi vedere
   `indirizzo random del controller = 73:70:65:65:64:6D (resolvable-private)` (solo la prima volta) e
   `TX 'Telecomando salotto / on': 1 frame, 1 ripetizioni, intervallo 20 ms, da 73:70:65:65:64:6D (random) in ~400 ms`.
   * Errore `LE_Set_Random_Address rifiutato dal controller` → mandami il log: è il punto critico.
   * Se il telecomando era di tipo **public** (fase 1) la trasmissione dà errore: dimmelo, nella fase 3
     c'è l'impostazione per usare quell'indirizzo come MAC Bluetooth dell'ESP32.
5. **Verifica con nRF Connect** (fondamentale se la lampada non reagisce): avvia lo scanner sul telefono, premi
   "on" dalla pagina e controlla che compaia `73:70:65:65:64:6D` con lo stesso manufacturer data (FFF0 …)
   e flags `0x1A` dell'originale. Mandami uno screenshot dell'originale e di quello dell'ESP32.
6. Se la lampada non reagisce, in **modifica** → ✎ sul pulsante prova in quest'ordine e dimmi cosa succede:
   durata 800 ms; durata 1500 ms; intervallo 30 ms; ripetizioni 3 con pausa 150 ms.
7. Premi un tasto sul **telecomando fisico**: sotto il nome del telecomando deve comparire
   "Ultimo pulsante: on (telecomando fisico)".
8. Modalità **modifica**: rinomina telecomando e pulsanti, spostali (◀ ▶ ▲ ▼), elimina un pulsante,
   poi **riavvia** l'ESP32: tutto deve essere ancora lì (log: `caricati 1 telecomandi` + elenco).
9. Premi due pulsanti in rapida successione: il secondo deve dare "Trasmissione già in corso" (409).

**Mandami**: log completo dall'apprendimento del primo pulsante fino alla prima prova, l'esito sulla lampada,
e il JSON di `http://lampade.local/api/remotes/full`.

---

## Fase 3 — Endpoint `/api/press`, `/api/remotes`, token

Test su PC (facoltativo): `make -C test/host` → `... controlli superati, 0 falliti`.

1. Flash firmware + filesystem.
2. Da PC (sostituisci i nomi con i tuoi):
   ```bash
   curl -i 'http://lampade.local/api/remotes'
   curl -i -X POST http://lampade.local/api/press -H 'Content-Type: application/json' -d '{"remote":"salotto","button":"on"}'
   curl -i 'http://lampade.local/api/press?remote=Telecomando%20Salotto&button=ON'
   curl -i 'http://lampade.local/api/press?remote=telecomando-salotto&button=off'
   curl -i 'http://lampade.local/api/press?remote=cucina&button=on'        # 404 + elenco "remotes"
   curl -i 'http://lampade.local/api/press?remote=salotto&button=boh'      # 404 + elenco "buttons"
   ```
   Se hai un pulsante con accenti (es. "Luminosità su") prova `button=luminosita%20su` e `button=luminosita-su`.
3. **409**: lancia due richieste quasi insieme:
   `curl -s 'http://lampade.local/api/press?remote=salotto&button=on' & curl -s 'http://lampade.local/api/press?remote=salotto&button=off'`
   → una risponde `"status":"ok"`, l'altra `"status":"busy"` (409).
4. `GET /api/remotes` deve mostrare `last` con `"source":"api"` e, dopo qualche minuto dalla connessione Wi-Fi,
   anche `epoch` (ora sincronizzata via SNTP).
5. **Token**: Impostazioni → imposta un token. Poi:
   * `curl -i 'http://lampade.local/api/remotes'` → 401
   * `curl -i -H 'Authorization: Bearer TUO_TOKEN' 'http://lampade.local/api/remotes'` → 200
   * `curl -i 'http://lampade.local/api/press?remote=salotto&button=on&token=TUO_TOKEN'` → 200
   * apri la pagina da un altro browser/finestra anonima: deve chiederti il token.
   Rimuovi il token (campo vuoto → Salva) se non ti serve.
6. Se in fase 1 il telecomando risultava `public`: Impostazioni → MAC Bluetooth pubblico = `73:70:65:65:64:6D`
   → Salva e riavvia. Log all'avvio: `MAC Bluetooth pubblico forzato a 73:70:65:65:64:6D: ESP_OK` e
   `BLE pronto. Indirizzo pubblico 73:70:65:65:64:6D`. In modifica telecomando imposta tipo indirizzo `public`.

**Mandami**: l'output dei `curl -i` dei punti 2-3 e le righe di log `press remote=... -> ...`.

---

## Fase 4 — Protocollo FanLamp (FanLamp Pro / LampSmart Pro)

Codec portati da ha-ble-adv (`custom_components/ble_adv/codecs/fanlamp.py`, `utils.py`, `models.py`,
`__init__.py`) con riscontro su ESPHome `components/ble_adv_handler/fanlamp_pro.cpp`. Il test su PC
verifica i **144 vettori** di `tests/codecs/test_fanlamp.py`:
`make -C test/host` → `fanlamp: 38/38 vettori base ok`, `fanlamp: 106/106 vettori completi ok`.

1. Flash firmware + filesystem.
2. **Riconoscimento** — scheda Rilevati:
   * apri l'app FanLamp Pro sul telefono e accendi/spegni una lampada: deve comparire una voce con badge
     **FanLamp**, riga "Decodificato: fanlamp_pro_v3 cmd 0x10 (luce on) ... id 0x........ idx N tx N seed ...".
     Annotati la variante (`fanlamp_pro_v1`/`v2`/`v3`).
   * se hai un telecomando fisico FanLamp premi un tasto: stesso badge, variante tipo `remote_v1`/`remote_v3`.
3. **Emulazione** (strada più semplice, nessun abbinamento): sulla voce dell'app (o del telecomando fisico)
   **Salva come telecomando…** → poi **+ aggiungi pulsante** → `on` → Avvia → premi ON nell'app/telecomando.
   Il riquadro deve mostrare `Comando: fanlamp_pro_v3 cmd 0x10 (luce on) ...` (salvato come comando, non raw).
   Poi **Prova**: la lampada deve accendersi (l'ESP32 usa lo stesso id dell'app, con contatore e seed nuovi).
   Log: `TX 'xxx / on': 1 frame ... da indirizzo ESP (random) in ~750 ms`.
4. **Abbinamento** (l'ESP32 diventa un nuovo telecomando):
   **Telecomandi → + Abbina l'ESP32 come nuovo telecomando** → nome, variante (quella vista al punto 2,
   default v3) → Crea. Spegni la lampada dall'interruttore, riaccendila e **entro 5 s** premi **Abbina**.
   Poi prova on / off / bianco freddo / bianco caldo / 50% / notte.
   Log: `creato telecomando FanLamp virtuale [N] ... codec fanlamp_pro_v3 id 0x...`.
   Se non si abbina: riprova 2-3 volte, poi elimina e ricrea con v2 e v1.
5. **Apprendimento su telecomando virtuale**: + aggiungi pulsante su quello abbinato e premi un tasto
   sull'app o sul telecomando fisico FanLamp: viene salvato il comando (qualsiasi id di origine).
6. **+ comando predefinito**: aggiungi "luce piena" ecc.; in modifica (✎) puoi cambiare cmd/param/args.
7. **Ultimo pulsante**: premendo i tasti del telecomando fisico salvato al punto 3, la riga
   "Ultimo pulsante" si aggiorna.
8. `/api/press` funziona allo stesso modo: `curl 'http://lampade.local/api/press?remote=camera&button=on'`.

**Mandami**: le righe "Decodificato" dei rilevati FanLamp (app e telecomando), il log di Abbina + on/off, e
cosa ha fatto la lampada per ciascuna variante provata.

---

## Fase 5 — Diagnostica, OTA, backup, rifiniture

1. Flash firmware + filesystem (l'ultima volta via USB; da qui in poi puoi usare l'OTA).
2. **Diagnostica** (telecomando raw GM-2.4G):
   * scegli `★ Telecomando salotto (raw:73:70:65:65:64:6D)` → **Registra**;
   * premi **3 volte lo stesso tasto**, poi **3 tasti diversi** una volta ciascuno;
   * la tabella mostra ogni pressione con i byte in giallo dove cambiano rispetto alla precedente, la colonna
     "pulsante" indica il pulsante salvato più simile; il riquadro **Analisi** riassume quali byte cambiano
     tra pulsanti (comando) e tra pressioni dello stesso pulsante (contatore).
   * **Prova strategie**: "usa" su una riga → *replay esatto* → Invia; poi *replay con byte incrementato*
     (l'indice viene proposto dall'analisi) → Invia più volte. Prova anche togliendo "clona l'indirizzo".
     Annota quale combinazione accende/spegne la lampada. Se funziona solo l'incremento, **Salva** la
     strategia nel pulsante.
   * Log: `diagnostica: registrazione di raw:...`, `diagnostica: invio ... (73:70:65:65:64:6D)`.
3. **Backup**: Impostazioni → **Esporta JSON** (scarica il file). Cancella un pulsante, poi **Importa** il file
   in modalità "sostituisci tutto": torna tutto come prima (log `importati N telecomandi (sostituzione)`).
4. **OTA firmware**: `pio run -e esp32dev` → Impostazioni → Aggiornamento → scegli
   `.pio/build/esp32dev/firmware.bin` → Carica firmware. Barra di avanzamento, poi riavvio automatico.
   Log: `aggiornamento firmware: ... byte su 'ota_1'`, `10%` … `100%`, `firmware aggiornato, riavvio`.
   Dopo il riavvio (seriale): `Hub telecomandi lampade 1.0.0`.
5. **OTA pagina web**: `pio run -e esp32dev -t buildfs` → carica `.pio/build/esp32dev/littlefs.bin`
   con "Carica filesystem" → ricarica la pagina. I telecomandi restano (sono in NVS, non in LittleFS).
6. **Captive portal di recupero**: spegni il router (o cambia password): dopo 5 tentativi falliti
   l'ESP32 riapre `Lampade-Setup-XXXX` continuando a riprovare la rete salvata.
7. Stato: dopo qualche ora di funzionamento controlla in **Stato** memoria libera minima e pacchetti persi.

**Mandami**: lo screenshot della Diagnostica dopo il punto 2 (con l'analisi) e l'esito delle strategie.

---

## Fase 6 — Alexa in locale (bridge Philips Hue emulato)

Requisiti: Echo e ESP32 sulla **stessa rete Wi-Fi** (stessa sottorete, niente rete "ospiti" o isolamento dei client).

1. Flash firmware + filesystem (o OTA di entrambi).
2. Scheda **Alexa** → spunta **attiva** → **Crea dai telecomandi** (propone una lampadina per ogni telecomando
   che ha un pulsante "on"; riconosce "off", "luminosità su/giù" dal nome) → controlla nomi e pulsanti → **Salva**.
   Log: `configurazione salvata: attivo, N dispositivi` e, dopo la connessione Wi-Fi,
   `SSDP in ascolto (bridge Hue emulato su http://192.168.x.y/description.xml)`.
3. Di' **"Alexa, cerca dispositivi"**. Durante la ricerca nel log devono comparire
   `description.xml richiesto (scoperta Alexa in corso)` e `registrazione utente Hue: {"devicetype":...}`.
   Alla fine Alexa annuncia le lampadine trovate (nell'app: Dispositivi → Luci).
4. Prova: "Alexa, accendi salotto", "Alexa, spegni salotto", "Alexa, imposta salotto al 30%".
   Log: `'salotto' -> accendi` seguito da `TX 'Telecomando salotto / on' ...`.
5. Routine: crea nell'app Alexa una routine che spegne due lampade insieme: le trasmissioni partono una dopo
   l'altra (nessun errore "dispositivo non risponde").
6. Premi "off" sul telecomando fisico, poi apri la lampadina nell'app Alexa: deve risultare spenta.

Se la ricerca non trova nulla: verifica nel log che compaia `description.xml richiesto`. Se non compare
l'Echo non vede l'annuncio SSDP (multicast bloccato dal router/mesh): mandami il log e il modello del router.
