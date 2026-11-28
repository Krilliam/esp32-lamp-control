#pragma once
// Alexa senza cloud: l'ESP32 si presenta come un bridge Philips Hue (prima generazione).
// Ogni "dispositivo Alexa" è una lampadina virtuale collegata ai pulsanti di un telecomando:
//   accendi -> pulsante "on", spegni -> pulsante "off" (o lo stesso, se il telecomando ha un solo tasto),
//   luminosità -> pressioni ripetute dei pulsanti "su"/"giù" (opzionali).
#include <string>
#include "esp_http_server.h"
#include "hub/hub.h"
#include "hub/store.h"

struct cJSON;

namespace alexa {

void begin(hub::Hub *hub, hub::IKeyValueStore *store);

// Configurazione per la pagina web
std::string config_json();
bool set_config(const cJSON *body, std::string &err);

// Handler HTTP dell'API Hue (registrati dal server web; NON protetti da token: Alexa non lo supporta)
esp_err_t http_description(httpd_req_t *req);  // GET  /description.xml
esp_err_t http_register(httpd_req_t *req);     // POST /api
esp_err_t http_get(httpd_req_t *req);          // GET  /api/<utente>[/lights[/<id>]]
esp_err_t http_put(httpd_req_t *req);          // PUT  /api/<utente>/lights/<id>/state
// true se la richiesta GET /api/* è dell'API Hue (altrimenti il server risponde 404)
bool enabled();

}  // namespace alexa
