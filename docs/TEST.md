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
