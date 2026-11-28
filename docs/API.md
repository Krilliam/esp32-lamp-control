# API HTTP

Base: `http://lampade.local` (o l'IP dell'ESP32). Tutte le risposte sono JSON.

## Autenticazione (opzionale)

Se nella pagina **Impostazioni** è impostato un token, ogni chiamata a `/api/*` (tranne `/api/status`)
deve includerlo in uno di questi modi:

```
Authorization: Bearer <token>
X-Api-Token: <token>
?token=<token>            (comodo per i GET da browser/automazioni semplici)
```

Senza token valido: `401 {"ok":false,"error":"token mancante o errato"}`.

## Premere un pulsante

```
POST /api/press           {"remote":"salotto","button":"on"}
GET  /api/press?remote=salotto&button=on
```

Ricerca dei nomi: maiuscole/minuscole e accenti ignorati, slug accettato, e una parte del nome a parole
intere se individua un solo telecomando/pulsante. Esempi validi per *"Telecomando salotto"*:
`Telecomando salotto`, `telecomando-salotto`, `TELECOMANDO SALOTTO`, `salotto`.
Per *"Luminosità su"*: `luminosita su`, `luminosità-su`, `luminosita-su`.

| Codice | Significato | Corpo |
|---|---|---|
| 200 | comando accodato e trasmesso | `{"ok":true,"status":"ok","remote":"Telecomando salotto","button":"on"}` |
| 400 | parametri mancanti | `{"ok":false,"error":"..."}` |
| 404 | telecomando o pulsante inesistente / ambiguo | `{"ok":false,"status":"not_found","error":"...","remotes":["..."]}` oppure `"buttons":[...]` |
| 409 | l'ESP32 sta già trasmettendo | `{"ok":false,"status":"busy","error":"trasmissione già in corso"}` |
| 500 | errore di trasmissione | `{"ok":false,"status":"error","error":"..."}` |

Una trasmissione dura quanto la "durata raffica" del pulsante (default 400 ms raw, 600 ms fanlamp):
per inviare più comandi di seguito, riprova dopo un 409 con una breve attesa.

## Elenco telecomandi

```
GET /api/remotes
{"remotes":[{"name":"Telecomando salotto","slug":"telecomando-salotto","protocol":"raw",
  "buttons":[{"name":"on","slug":"on"},{"name":"off","slug":"off"}],
  "last":{"button":"on","source":"physical","age_s":12,"epoch":1764270000}}],
 "busy":false}
```

`last` è l'ultimo pulsante premuto (dal telecomando fisico — rilevato in scansione — dalla pagina web o
via API); `epoch` è presente solo se l'ora è sincronizzata (SNTP).

## Esempi

```bash
curl -X POST http://lampade.local/api/press -H 'Content-Type: application/json' \
     -d '{"remote":"salotto","button":"on"}'
curl 'http://lampade.local/api/press?remote=salotto&button=off&token=SEGRETO'
```

Home Assistant (`configuration.yaml`):

```yaml
rest_command:
  lampada_salotto:
    url: "http://lampade.local/api/press"
    method: POST
    headers:
      Authorization: "Bearer SEGRETO"
    content_type: "application/json"
    payload: '{"remote":"salotto","button":"{{ button }}"}'
```

## API usate dalla pagina web

| Metodo | Percorso | Descrizione |
|---|---|---|
| GET | `/api/status` | stato (Wi-Fi, BLE, memoria, versione) |
| GET | `/api/detected[?all=1]` | dispositivi rilevati |
| POST | `/api/detected/clear` | svuota l'elenco |
| GET | `/api/remotes/full` | telecomandi con tutti i dati |
| POST | `/api/remote/save` | `{key,name}` salva un rilevato · `{id,...}` modifica · `{name,protocol,...}` crea |
| POST | `/api/remote/delete` | `{id}` |
| POST | `/api/remote/reorder` | `{ids:[...]}` |
| POST | `/api/button/save` | `{remote_id,id?,name,tx,data}` |
| POST | `/api/button/delete` | `{remote_id,id}` |
| POST | `/api/button/reorder` | `{remote_id,ids:[...]}` |
| POST | `/api/button/test` | `{remote_id,id}` premi per id |
| POST | `/api/learn/start` | `{remote_id,button_id?,name}` |
| GET | `/api/learn/status` | stato dell'apprendimento |
| POST | `/api/learn/cancel` | |
| GET/POST | `/api/settings` | token, MAC BT, scansione |
| GET/POST | `/api/alexa` | `{enabled, devices:[{id,name,remote_id,on,off,up,down}]}` |
| GET | `/api/log?since=N` | righe di log |
| POST | `/api/reboot` | riavvio |

## API Philips Hue emulata (Alexa)

Attiva solo con Alexa abilitata, **senza token** (gli Echo non lo supportano): `GET /description.xml`,
`POST /api`, `GET /api/<utente>[/lights[/<id>]]`, `PUT /api/<utente>/lights/<id>/state` con `{"on":true,"bri":127}`,
più la scoperta SSDP su UDP 1900.
