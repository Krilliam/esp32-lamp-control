# Hub lampade su Raspberry Pi Zero 2 W

Versione Linux dell'hub (architettura in [../linux/README.md](../linux/README.md)) su **Raspberry Pi Zero 2 W**:
quad-core Cortex-A53 (64 bit), 512 MB di RAM, Wi-Fi 2,4 GHz + Bluetooth 4.2 integrati (chip Cypress/Infineon).

Cosa funziona: pagina web, rilevati, apprendimento, protocolli raw e FanLamp, `/api/press`, diagnostica, backup,
**Alexa locale** (Echo Dot 3) e, con `--matter`, **Google Home / Nest** tramite bridge Matter.

> ⚠️ Non l'ho potuto provare su una scheda reale. Il Bluetooth del Raspberry è ben supportato da Raspberry Pi OS,
> quindi qui l'incertezza principale è il comportamento del chip con l'indirizzo clonato (stessa verifica dell'ESP32).

## Cosa serve

* Raspberry Pi Zero 2 W, alimentatore micro-USB 5 V / 2,5 A, microSD da almeno 8 GB (meglio A1/A2).
* Un PC con **Raspberry Pi Imager** (<https://www.raspberrypi.com/software/>).
* Rete Wi-Fi a 2,4 GHz.

## 1. Sistema operativo: Raspberry Pi OS Lite (64-bit)

1. Raspberry Pi Imager → Dispositivo **Raspberry Pi Zero 2 W** → Sistema operativo
   **Raspberry Pi OS (other) → Raspberry Pi OS Lite (64-bit)** → scheda SD.
2. **Modifica impostazioni** (rotella / "Edit settings"), prima di scrivere:
   * nome host: `lampade` (la pagina sarà su http://lampade.local);
   * nome utente e password;
   * **Wi-Fi**: nome rete, password, paese **IT**;
   * Servizi → **abilita SSH**.
3. Scrivi la SD, inseriscila nel Pi e alimentalo. Dopo 1-2 minuti: `ssh utente@lampade.local`.

## 2. Aggiorna il sistema

```bash
sudo apt update && sudo apt full-upgrade -y
sudo reboot
```

## 3. Verifica il Bluetooth

```bash
ls /sys/class/bluetooth/              # deve comparire hci0
systemctl status hciuart --no-pager   # su alcune versioni il chip è inizializzato da questo servizio
```

Se manca `hci0`:

* controlla che in `/boot/firmware/config.txt` **non** ci sia `dtoverlay=disable-bt`;
* `sudo apt install --reinstall pi-bluetooth bluez-firmware && sudo reboot`.

Lo script **non** tocca `hciuart` (deve restare attivo): disattiva solo `bluetooth` (bluetoothd).

## 4. Installa l'hub

Se il repository GitHub è **privato**, `git clone` chiede utente e un *personal access token*
(GitHub → Settings → Developer settings → Personal access tokens, permesso di sola lettura) al posto della password.

```bash
sudo apt install -y git
git clone https://github.com/krilliam/esp32-lamp-control.git
cd esp32-lamp-control
git checkout ccr-4af93484-2jpkty     # finché questo lavoro non è unito al branch principale
sudo ./raspberry-pi-zero-2w/install.sh            # hub + Alexa
# oppure
sudo ./raspberry-pi-zero-2w/install.sh --matter   # hub + Alexa + Google Home/Nest (Matter)
```

Lo script:

* installa i pacchetti e **compila** il programma (~10 minuti; crea uno swap temporaneo se serve);
* lo installa in `/opt/lamp-hub` come servizio `lamp-hub` che parte all'avvio;
* **disattiva bluetoothd** (l'hub usa il chip Bluetooth in esclusiva);
* imposta il nome host `lampade` (già impostato da Imager: nessun cambiamento);
* con `--matter` scarica Node.js 22 (arm64) e installa il bridge Matter (servizio `lamp-hub-matter`).

> Con Raspberry Pi OS a **32 bit** funziona lo stesso (Node.js armv7l), ma il 64 bit è consigliato.

## 5. Avvio e verifica

```bash
systemctl status lamp-hub          # deve essere "active (running)"
journalctl -u lamp-hub -f          # log in tempo reale (Ctrl+C per uscire)
```

All'avvio nel log devi vedere:

```
I (...) main: === Hub telecomandi lampade 1.0.0-linux (raspberry-pi-zero-2w) ===
I (...) radio: BLE pronto su hci0. Indirizzo pubblico ..., random statico ...
I (...) radio: scansione passiva avviata (intervallo 50 ms, finestra 30 ms)
I (...) web: server HTTP sulla porta 80 (pagina: /opt/lamp-hub/www)
I (...) alexa: SSDP in ascolto (bridge Hue emulato su http://192.168.x.y/description.xml)
```

Apri **http://lampade.local**. Da qui i test sono quelli di [docs/TEST.md](../docs/TEST.md) (fasi 1-6), con il
log letto da `journalctl -u lamp-hub -f` invece che dalla seriale.

### Alexa (Echo Dot 3)

Scheda **Alexa / Google** → spunta "attiva" → "Crea dai telecomandi" → Salva → "Alexa, cerca dispositivi".

### Google Home / Nest (solo con `--matter`)

1. Configura prima le lampadine nella scheda **Alexa / Google** (servono anche per Google).
2. Nella stessa scheda compare il riquadro **Google Home / Matter** con il **codice di abbinamento**
   (anche: `journalctl -u lamp-hub-matter | grep Codice`).
3. App Google Home → **+** → **Dispositivo** → **Nuovo dispositivo** → scegli la casa → **Matter** →
   "Configura senza QR code" → inserisci il codice. Il telefono deve avere il Bluetooth attivo e stare sulla
   stessa rete Wi-Fi; il Nest fa da controller Matter.
4. Compaiono le luci con i nomi scelti: "Ok Google, spegni salotto".

Se cambi le lampadine nella pagina, il bridge si riavvia da solo e Google aggiorna l'elenco.

## Aggiornamento

```bash
cd ~/esp32-lamp-control && git pull
sudo ./raspberry-pi-zero-2w/install.sh            # aggiungi --matter se lo usavi
```

La configurazione (`/var/lib/lamp-hub`) e gli abbinamenti Matter restano.

## Problemi comuni

| Sintomo | Causa / rimedio |
|---|---|
| `accesso esclusivo a hci0 fallito` | bluetoothd attivo: `sudo systemctl disable --now bluetooth && sudo systemctl restart lamp-hub` |
| `socket HCI non disponibile` / `timeout del comando HCI` | chip non inizializzato: `sudo systemctl restart hciuart && sudo systemctl restart lamp-hub` |
| `impossibile ascoltare sulla porta 80` | un altro server web occupa la porta: disattivalo, oppure reinstalla con `--port 8080` (ma Alexa vuole la 80) |
| la pagina non si apre su `lampade.local` | usa l'IP (`hostname -I`) |
| Alexa non trova nulla | Echo e Pi sulla stessa rete; nel log deve comparire `description.xml richiesto` durante la ricerca |
| `il controller rifiuta intervalli < 100 ms` | limite del chip: la raffica usa 100 ms; aumenta la durata se la lampada non reagisce |
| Wi-Fi lento mentre trasmette | Wi-Fi e Bluetooth condividono l'antenna: normale durante le raffiche |
| SSH e pagina si bloccano con l'hub acceso | Wi-Fi e Bluetooth condividono chip e antenna. Impostazioni → Scansione BLE: **intervallo 200, finestra 30, modalità leggera** (valori predefiniti dalla versione con modalità leggera); l'installazione disattiva anche il risparmio energetico del Wi-Fi. Se non basta: chiavetta Bluetooth USB (`--hci 1`) o adattatore Ethernet |

Disinstallazione: `sudo ./linux/scripts/uninstall.sh` (`--purge` cancella anche la configurazione).
