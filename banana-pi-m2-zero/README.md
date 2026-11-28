# Hub lampade su Banana Pi BPI-M2 Zero

Versione Linux dell'hub (architettura in [../linux/README.md](../linux/README.md)) su **Banana Pi BPI-M2 Zero**:
Allwinner H2+ quad-core Cortex-A7 (32 bit), 512 MB di RAM, Wi-Fi + Bluetooth 4.x integrati (modulo AP6212).

Cosa funziona: pagina web, rilevati, apprendimento, protocolli raw e FanLamp, `/api/press`, diagnostica, backup,
**Alexa locale** (Echo Dot 3) e, con `--matter`, **Google Home / Nest** tramite bridge Matter.

> ⚠️ Non l'ho potuto provare su una scheda reale. Il punto più incerto su questa scheda è il **Bluetooth
> dell'AP6212 sotto Armbian**: va verificato al passo 3 prima di installare.

## Cosa serve

* Banana Pi BPI-M2 Zero, alimentatore micro-USB da 5 V / 2 A, scheda microSD da almeno 8 GB (meglio A1/A2).
* Un PC per scrivere la microSD (balenaEtcher o Raspberry Pi Imager → "usa immagine personalizzata").
* Rete Wi-Fi a 2,4 GHz (l'AP6212 non supporta i 5 GHz).

## 1. Sistema operativo: Armbian

1. Scarica **Armbian** per *Banana Pi M2 Zero* da <https://www.armbian.com/> (cerca "bananapim2zero"),
   versione **minimal/CLI** (senza desktop) basata su Debian (bookworm o successiva).
   La scheda è tra quelle mantenute dalla comunità Armbian: se non trovi un'immagine recente, va bene anche
   l'ultima disponibile.
2. Scrivi l'immagine sulla microSD, inseriscila e alimenta la scheda.
3. Primo accesso: la scheda non ha Ethernet, quindi usa **HDMI (mini) + tastiera USB (OTG)** oppure un
   **adattatore seriale USB-TTL** sui pin UART (115200 baud). Login `root`, password `1234`: Armbian chiede di
   cambiarla e di creare un utente.
4. Collega il Wi-Fi: `sudo nmtui` → "Activate a connection", oppure `sudo armbian-config` → Network.
5. Abilita SSH (di solito è già attivo) e da qui in poi lavora dal PC: `ssh utente@<ip-della-scheda>`.

## 2. Aggiorna il sistema

```bash
sudo apt update && sudo apt full-upgrade -y
sudo reboot
```

## 3. Verifica il Bluetooth (importante)

```bash
ls /sys/class/bluetooth/          # deve comparire hci0
sudo dmesg | grep -i -E "bluetooth|hci|brcm|bcm43"
```

* Se compare `hci0` → ok, vai al passo 4.
* Se **non** compare:
  1. controlla che il firmware ci sia: `ls /lib/firmware/brcm/ | grep -i 4343` (serve un file `BCM43430A1*.hcd`);
     se manca: `sudo apt install armbian-firmware-full` e riavvia;
  2. in `sudo armbian-config` → System → Hardware, abilita eventuali overlay "uart1"/"bluetooth" e riavvia;
  3. su alcune immagini il Bluetooth dell'AP6212 si attiva con
     `sudo btattach -B /dev/ttyS1 -P bcm -S 1500000 &` (porta e velocità dipendono dall'immagine).
  Se nessuna funziona mandami l'output di `dmesg` e di `ls /lib/firmware/brcm/`.

## 4. Installa l'hub

Se il repository GitHub è **privato**, `git clone` chiede utente e un *personal access token*
(GitHub → Settings → Developer settings → Personal access tokens, permesso di sola lettura) al posto della password.

```bash
sudo apt install -y git
git clone https://github.com/krilliam/esp32-lamp-control.git
cd esp32-lamp-control
git checkout ccr-4af93484-2jpkty     # finché questo lavoro non è unito al branch principale
sudo ./banana-pi-m2-zero/install.sh            # hub + Alexa
# oppure
sudo ./banana-pi-m2-zero/install.sh --matter   # hub + Alexa + Google Home/Nest (Matter)
```

Lo script:

* installa i pacchetti, **compila** il programma (10-20 minuti su questa scheda; crea uno swap temporaneo se serve);
* lo installa in `/opt/lamp-hub` come servizio `lamp-hub` che parte all'avvio;
* **disattiva bluetoothd** (l'hub usa il chip Bluetooth in esclusiva);
* imposta il nome host `lampade` → la pagina è su **http://lampade.local** (`--no-hostname` per non cambiarlo);
* con `--matter` scarica Node.js 22 (armv7l) e installa il bridge Matter (servizio `lamp-hub-matter`).

## 5. Avvio e verifica

```bash
systemctl status lamp-hub          # deve essere "active (running)"
journalctl -u lamp-hub -f          # log in tempo reale (Ctrl+C per uscire)
```

All'avvio nel log devi vedere:

```
I (...) main: === Hub telecomandi lampade 1.0.0-linux (banana-pi-m2-zero) ===
I (...) radio: BLE pronto su hci0. Indirizzo pubblico ..., random statico ...
I (...) radio: scansione passiva avviata (intervallo 50 ms, finestra 30 ms)
I (...) web: server HTTP sulla porta 80 (pagina: /opt/lamp-hub/www)
I (...) alexa: SSDP in ascolto (bridge Hue emulato su http://192.168.x.y/description.xml)
```

Apri **http://lampade.local** (o `http://<ip>`). Da qui i test sono quelli di [docs/TEST.md](../docs/TEST.md)
(fasi 1-6), con il log letto da `journalctl -u lamp-hub -f` invece che dalla seriale.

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
Il bridge si può aggiungere anche ad Alexa o Apple Home dalle rispettive app ("condividi" il dispositivo dall'app
Google Home → Impostazioni dispositivo → App e servizi collegati).

## Aggiornamento

```bash
cd ~/esp32-lamp-control && git pull
sudo ./banana-pi-m2-zero/install.sh            # aggiungi --matter se lo usavi
```

La configurazione (`/var/lib/lamp-hub`) e gli abbinamenti Matter restano.

## Problemi comuni

| Sintomo | Causa / rimedio |
|---|---|
| `accesso esclusivo a hci0 fallito` | bluetoothd attivo: `sudo systemctl disable --now bluetooth && sudo systemctl restart lamp-hub` |
| `socket HCI non disponibile` | kernel senza Bluetooth o chip non inizializzato: vedi passo 3 |
| `impossibile ascoltare sulla porta 80` | un altro server web (es. lighttpd) occupa la porta: disattivalo, oppure reinstalla con `--port 8080` (ma Alexa vuole la 80) |
| la pagina non si apre su `lampade.local` | usa l'IP (`hostname -I`); Windows senza Bonjour non risolve `.local` |
| Alexa non trova nulla | Echo e scheda sulla stessa rete; nel log deve comparire `description.xml richiesto` durante la ricerca |
| `il controller rifiuta intervalli < 100 ms` | limite del chip: la raffica usa 100 ms; aumenta la durata se la lampada non reagisce |
| la scheda si blocca durante la compilazione | alimentatore debole o SD lenta: usa 5 V / 2 A e una SD A1/A2 |

Disinstallazione: `sudo ./linux/scripts/uninstall.sh` (`--purge` cancella anche la configurazione).
