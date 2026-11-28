// Emulazione bridge Philips Hue v1 per Alexa (stesso approccio di FauxmoESP / emulated_hue di Home Assistant).
//
// Scoperta: l'Echo invia M-SEARCH SSDP su 239.255.255.250:1900; rispondiamo con LOCATION
// http://<ip>:80/description.xml. Poi l'Echo usa l'API REST Hue:
//   POST /api                         -> crea "utente"
//   GET  /api/<u>/lights              -> elenco lampadine
//   GET  /api/<u>/lights/<id>         -> stato di una lampadina
//   PUT  /api/<u>/lights/<id>/state   -> {"on":true,"bri":200}
// L'Echo Dot di 3a generazione richiede che il bridge risponda sulla porta 80 (è quella del nostro server).
#include "alexa/alexa_hue.h"

#include <cstring>
#include <mutex>
#include <vector>
#include "cJSON.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "platform/wifi.h"

static const char *TAG = "alexa";

namespace alexa {

struct Device {
  int id = 0;
  std::string name;
  int remote_id = 0;
  int on_btn = 0, off_btn = 0, up_btn = 0, down_btn = 0;
  // stato (RAM)
  bool on = false;
  int bri = 254;
};

struct Action {
  int remote_id, button_id, times;
};

static hub::Hub *s_hub = nullptr;
static hub::IKeyValueStore *s_store = nullptr;
static std::mutex s_mtx;
static bool s_enabled = false;
static std::vector<Device> s_devices;
static QueueHandle_t s_queue = nullptr;
static uint8_t s_mac[6];
static char s_mac_hex[13];  // "aabbccddeeff"

bool enabled() { return s_enabled; }

static std::string print(cJSON *o) {
  char *s = cJSON_PrintUnformatted(o);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(o);
  return out;
}

static Device *find(int id) {
  for (auto &d : s_devices)
    if (d.id == id) return &d;
  return nullptr;
}

// ------------------------------------------------------------------ configurazione

static int num(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItem(o, k);
  return cJSON_IsNumber(v) ? v->valueint : 0;
}

static cJSON *config_obj() {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "enabled", s_enabled);
  cJSON *arr = cJSON_AddArrayToObject(o, "devices");
  for (auto &d : s_devices) {
    cJSON *x = cJSON_CreateObject();
    cJSON_AddNumberToObject(x, "id", d.id);
    cJSON_AddStringToObject(x, "name", d.name.c_str());
    cJSON_AddNumberToObject(x, "remote_id", d.remote_id);
    cJSON_AddNumberToObject(x, "on", d.on_btn);
    cJSON_AddNumberToObject(x, "off", d.off_btn);
    cJSON_AddNumberToObject(x, "up", d.up_btn);
    cJSON_AddNumberToObject(x, "down", d.down_btn);
    cJSON_AddItemToArray(arr, x);
  }
  return o;
}

static bool parse_config(const cJSON *o, bool &en, std::vector<Device> &out, std::string &err) {
  en = cJSON_IsTrue(cJSON_GetObjectItem(o, "enabled"));
  out.clear();
  const cJSON *it;
  int next = 1;
  cJSON_ArrayForEach(it, cJSON_GetObjectItem(o, "devices")) next = std::max(next, num(it, "id") + 1);
  cJSON_ArrayForEach(it, cJSON_GetObjectItem(o, "devices")) {
    Device d;
    d.id = num(it, "id");
    if (d.id <= 0) d.id = next++;
    const char *n = cJSON_GetStringValue(cJSON_GetObjectItem(it, "name"));
    d.name = n ? n : "";
    while (!d.name.empty() && d.name.back() == ' ') d.name.pop_back();
    d.remote_id = num(it, "remote_id");
    d.on_btn = num(it, "on");
    d.off_btn = num(it, "off");
    d.up_btn = num(it, "up");
    d.down_btn = num(it, "down");
    if (d.name.empty() || d.name.size() > 32) {
      err = "nome del dispositivo Alexa vuoto o troppo lungo (max 32)";
      return false;
    }
    for (auto &x : out)
      if (strcasecmp(x.name.c_str(), d.name.c_str()) == 0) {
        err = "nome Alexa duplicato: " + d.name;
        return false;
      }
    if (!d.on_btn) {
      err = "\"" + d.name + "\": manca il pulsante di accensione";
      return false;
    }
    out.push_back(d);
  }
  if (out.size() > 30) {
    err = "massimo 30 dispositivi Alexa";
    return false;
  }
  return true;
}

std::string config_json() {
  std::lock_guard<std::mutex> l(s_mtx);
  return print(config_obj());
}

bool set_config(const cJSON *body, std::string &err) {
  bool en;
  std::vector<Device> devs;
  if (!parse_config(body, en, devs, err)) return false;
  for (auto &d : devs) {
    for (int b : {d.on_btn, d.off_btn, d.up_btn, d.down_btn})
      if (b && !s_hub->has_button(d.remote_id, b)) {
        err = "\"" + d.name + "\": pulsante inesistente nel telecomando scelto";
        return false;
      }
  }
  std::lock_guard<std::mutex> l(s_mtx);
  for (auto &d : devs)  // conserva lo stato dei dispositivi esistenti
    if (Device *old = find(d.id)) {
      d.on = old->on;
      d.bri = old->bri;
    }
  s_enabled = en;
  s_devices = devs;
  s_store->set("alexa", print(config_obj()));
  ESP_LOGI(TAG, "configurazione salvata: %s, %u dispositivi", en ? "attivo" : "disattivo", (unsigned) devs.size());
  return true;
}

// ------------------------------------------------------------------ esecuzione dei comandi
// Le pressioni avvengono in un task separato: l'Echo riceve subito la risposta e le trasmissioni
// (anche più lampade nella stessa routine) vengono fatte una dopo l'altra.

static void worker(void *) {
  Action a;
  for (;;) {
    if (xQueueReceive(s_queue, &a, portMAX_DELAY) != pdTRUE) continue;
    for (int i = 0; i < a.times; ++i) {
      std::string err;
      int waited = 0;
      hub::PressStatus st;
      while ((st = s_hub->press(a.remote_id, a.button_id, "alexa", err)) == hub::PressStatus::Busy && waited < 8000) {
        vTaskDelay(pdMS_TO_TICKS(50));
        waited += 50;
      }
      if (st != hub::PressStatus::Ok) ESP_LOGW(TAG, "pressione fallita: %s", err.c_str());
      // attende la fine della trasmissione prima della successiva
      while (s_hub->radio_busy()) vTaskDelay(pdMS_TO_TICKS(20));
    }
  }
}

static void enqueue(int rid, int bid, int times) {
  if (!bid || times <= 0) return;
  Action a = {rid, bid, times};
  if (xQueueSend(s_queue, &a, 0) != pdTRUE) ESP_LOGW(TAG, "coda comandi piena");
}

// ------------------------------------------------------------------ SSDP

static void ssdp_task(void *) {
  for (;;) {
    // attende la connessione alla rete di casa
    while (!platform::wifi_status().sta_connected) vTaskDelay(pdMS_TO_TICKS(1000));
    std::string ip = platform::wifi_status().ip;
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int one = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(1900);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    ip_mreq mreq = {};
    mreq.imr_multiaddr.s_addr = inet_addr("239.255.255.250");
    mreq.imr_interface.s_addr = inet_addr(ip.c_str());
    if (bind(sock, (sockaddr *) &addr, sizeof(addr)) < 0 ||
        setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
      ESP_LOGE(TAG, "SSDP: impossibile ascoltare su 1900");
      close(sock);
      vTaskDelay(pdMS_TO_TICKS(10000));
      continue;
    }
    timeval tv = {5, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ESP_LOGI(TAG, "SSDP in ascolto (bridge Hue emulato su http://%s/description.xml)", ip.c_str());
    char buf[600];
    while (platform::wifi_status().sta_connected && platform::wifi_status().ip == ip) {
      sockaddr_in from;
      socklen_t fl = sizeof(from);
      int n = recvfrom(sock, buf, sizeof(buf) - 1, 0, (sockaddr *) &from, &fl);
      if (n <= 0 || !s_enabled) continue;
      buf[n] = 0;
      if (!strstr(buf, "M-SEARCH")) continue;
      bool want = strcasestr(buf, "ssdp:all") || strcasestr(buf, "upnp:rootdevice") ||
                  strcasestr(buf, "device:basic:1");
      if (!want) continue;
      char resp[420];
      int l = snprintf(resp, sizeof(resp),
                       "HTTP/1.1 200 OK\r\n"
                       "EXT:\r\n"
                       "CACHE-CONTROL: max-age=100\r\n"
                       "LOCATION: http://%s:80/description.xml\r\n"
                       "SERVER: FreeRTOS/6.0.5, UPnP/1.0, IpBridge/1.17.0\r\n"
                       "hue-bridgeid: %02X%02X%02XFFFE%02X%02X%02X\r\n"
                       "ST: urn:schemas-upnp-org:device:basic:1\r\n"
                       "USN: uuid:2f402f80-da50-11e1-9b23-%s::upnp:rootdevice\r\n"
                       "\r\n",
                       ip.c_str(), s_mac[0], s_mac[1], s_mac[2], s_mac[3], s_mac[4], s_mac[5], s_mac_hex);
      vTaskDelay(pdMS_TO_TICKS(20 + (esp_random() % 80)));
      sendto(sock, resp, l, 0, (sockaddr *) &from, fl);
      ESP_LOGD(TAG, "SSDP: risposto a %s", inet_ntoa(from.sin_addr));
    }
    close(sock);
  }
}

// ------------------------------------------------------------------ stato da telecomando fisico / web / API

static void on_press(const hub::Remote &r, const hub::Button &b, const std::string &source) {
  if (source == "alexa") return;  // lo stato è già stato aggiornato dal comando Alexa
  std::lock_guard<std::mutex> l(s_mtx);
  for (auto &d : s_devices) {
    if (d.remote_id != r.id) continue;
    bool toggle = !d.off_btn || d.off_btn == d.on_btn;
    if (b.id == d.on_btn) d.on = toggle ? !d.on : true;
    else if (b.id == d.off_btn) d.on = false;
    else if (b.id == d.up_btn) d.on = true;
  }
}

void begin(hub::Hub *hub, hub::IKeyValueStore *store) {
  s_hub = hub;
  s_store = store;
  esp_read_mac(s_mac, ESP_MAC_WIFI_STA);
  snprintf(s_mac_hex, sizeof(s_mac_hex), "%02x%02x%02x%02x%02x%02x", s_mac[0], s_mac[1], s_mac[2], s_mac[3], s_mac[4],
           s_mac[5]);
  std::string js;
  if (store->get("alexa", js)) {
    cJSON *o = cJSON_Parse(js.c_str());
    std::string err;
    bool en;
    std::vector<Device> devs;
    if (o && parse_config(o, en, devs, err)) {
      s_enabled = en;
      s_devices = devs;
    }
    cJSON_Delete(o);
  }
  s_queue = xQueueCreate(16, sizeof(Action));
  xTaskCreate(worker, "alexa_tx", 4096, nullptr, 4, nullptr);
  xTaskCreate(ssdp_task, "ssdp", 3584, nullptr, 3, nullptr);
  hub->add_press_listener(on_press);
  ESP_LOGI(TAG, "Alexa (bridge Hue emulato): %s, %u dispositivi", s_enabled ? "attivo" : "disattivo",
           (unsigned) s_devices.size());
}

// ------------------------------------------------------------------ API Hue

static esp_err_t send(httpd_req_t *req, const char *type, const std::string &body) {
  httpd_resp_set_type(req, type);
  return httpd_resp_send(req, body.data(), body.size());
}

static cJSON *light_json(const Device &d) {
  cJSON *o = cJSON_CreateObject();
  cJSON *st = cJSON_AddObjectToObject(o, "state");
  cJSON_AddBoolToObject(st, "on", d.on);
  cJSON_AddNumberToObject(st, "bri", d.bri);
  cJSON_AddStringToObject(st, "alert", "none");
  cJSON_AddStringToObject(st, "mode", "homeautomation");
  cJSON_AddBoolToObject(st, "reachable", true);
  cJSON_AddStringToObject(o, "type", "Dimmable light");
  cJSON_AddStringToObject(o, "name", d.name.c_str());
  cJSON_AddStringToObject(o, "modelid", "LWB010");
  cJSON_AddStringToObject(o, "manufacturername", "Philips");
  cJSON_AddStringToObject(o, "productname", "Hue white lamp");
  char uid[40];
  snprintf(uid, sizeof(uid), "%02x:%02x:%02x:%02x:%02x:%02x:00:%02x-0b", s_mac[0], s_mac[1], s_mac[2], s_mac[3],
           s_mac[4], s_mac[5], d.id & 0xFF);
  cJSON_AddStringToObject(o, "uniqueid", uid);
  cJSON_AddStringToObject(o, "swversion", "1.46.13_r26312");
  return o;
}

static cJSON *lights_json() {
  cJSON *o = cJSON_CreateObject();
  for (auto &d : s_devices) cJSON_AddItemToObject(o, std::to_string(d.id).c_str(), light_json(d));
  return o;
}

static esp_err_t hue_error(httpd_req_t *req, int type, const char *addr, const char *desc) {
  cJSON *arr = cJSON_CreateArray();
  cJSON *e = cJSON_CreateObject();
  cJSON *ed = cJSON_AddObjectToObject(e, "error");
  cJSON_AddNumberToObject(ed, "type", type);
  cJSON_AddStringToObject(ed, "address", addr);
  cJSON_AddStringToObject(ed, "description", desc);
  cJSON_AddItemToArray(arr, e);
  return send(req, "application/json", print(arr));
}

esp_err_t http_description(httpd_req_t *req) {
  if (!s_enabled) return httpd_resp_send_404(req);
  std::string ip = platform::wifi_status().ip;
  char xml[1100];
  snprintf(xml, sizeof(xml),
           "<?xml version=\"1.0\" ?><root xmlns=\"urn:schemas-upnp-org:device-1-0\"><specVersion><major>1</major>"
           "<minor>0</minor></specVersion><URLBase>http://%s:80/</URLBase><device>"
           "<deviceType>urn:schemas-upnp-org:device:Basic:1</deviceType><friendlyName>Hub lampade (%s)</friendlyName>"
           "<manufacturer>Royal Philips Electronics</manufacturer><manufacturerURL>http://www.philips.com</manufacturerURL>"
           "<modelDescription>Philips hue Personal Wireless Lighting</modelDescription>"
           "<modelName>Philips hue bridge 2012</modelName><modelNumber>929000226503</modelNumber>"
           "<modelURL>http://www.meethue.com</modelURL><serialNumber>%s</serialNumber>"
           "<UDN>uuid:2f402f80-da50-11e1-9b23-%s</UDN><presentationURL>index.html</presentationURL></device></root>",
           ip.c_str(), ip.c_str(), s_mac_hex, s_mac_hex);
  ESP_LOGI(TAG, "description.xml richiesto (scoperta Alexa in corso)");
  return send(req, "text/xml", xml);
}

esp_err_t http_register(httpd_req_t *req) {
  if (!s_enabled) return httpd_resp_send_404(req);
  char buf[200];
  int n = req->content_len < sizeof(buf) - 1 ? httpd_req_recv(req, buf, req->content_len) : 0;
  buf[n > 0 ? n : 0] = 0;
  ESP_LOGI(TAG, "registrazione utente Hue: %s", buf);
  return send(req, "application/json", "[{\"success\":{\"username\":\"lampadehubalexa0000000000000000\"}}]");
}

// Spezza /api/<u>/lights/<id>/state in parti
static int split_path(const char *uri, std::string parts[5]) {
  const char *p = uri + 5;  // dopo "/api/"
  int n = 0;
  while (*p && *p != '?' && n < 5) {
    const char *s = strchr(p, '/');
    const char *q = strchr(p, '?');
    const char *end = s && (!q || s < q) ? s : (q ? q : p + strlen(p));
    parts[n++] = std::string(p, end - p);
    if (*end != '/') break;
    p = end + 1;
  }
  return n;
}

esp_err_t http_get(httpd_req_t *req) {
  if (!s_enabled) return httpd_resp_send_404(req);
  std::string parts[5];
  int n = split_path(req->uri, parts);
  std::lock_guard<std::mutex> l(s_mtx);
  if (n == 1) {  // GET /api/<u>: stato completo
    cJSON *o = cJSON_CreateObject();
    cJSON_AddItemToObject(o, "lights", lights_json());
    cJSON_AddObjectToObject(o, "groups");
    cJSON_AddObjectToObject(o, "config");
    return send(req, "application/json", print(o));
  }
  if (n == 2 && parts[1] == "lights") return send(req, "application/json", print(lights_json()));
  if (n == 3 && parts[1] == "lights") {
    Device *d = find(atoi(parts[2].c_str()));
    if (d) return send(req, "application/json", print(light_json(*d)));
    return hue_error(req, 3, req->uri, "resource not available");
  }
  return hue_error(req, 4, req->uri, "method not available");
}

esp_err_t http_put(httpd_req_t *req) {
  if (!s_enabled) return httpd_resp_send_404(req);
  std::string parts[5];
  int n = split_path(req->uri, parts);
  if (n != 4 || parts[1] != "lights" || parts[3] != "state") return hue_error(req, 4, req->uri, "method not available");
  char body[256];
  int len = req->content_len < sizeof(body) - 1 ? httpd_req_recv(req, body, req->content_len) : -1;
  if (len <= 0) return hue_error(req, 2, req->uri, "body contains invalid json");
  body[len] = 0;
  cJSON *j = cJSON_Parse(body);
  if (!j) return hue_error(req, 2, req->uri, "body contains invalid json");

  std::lock_guard<std::mutex> l(s_mtx);
  int id = atoi(parts[2].c_str());
  Device *d = find(id);
  if (!d) {
    cJSON_Delete(j);
    return hue_error(req, 3, req->uri, "resource not available");
  }
  cJSON *resp = cJSON_CreateArray();
  auto ok = [&](const char *key, cJSON *val) {
    cJSON *e = cJSON_CreateObject();
    cJSON *s = cJSON_AddObjectToObject(e, "success");
    char k[48];
    snprintf(k, sizeof(k), "/lights/%d/state/%s", id, key);
    cJSON_AddItemToObject(s, k, val);
    cJSON_AddItemToArray(resp, e);
  };
  bool toggle = !d->off_btn || d->off_btn == d->on_btn;
  const cJSON *on = cJSON_GetObjectItem(j, "on");
  const cJSON *bri = cJSON_GetObjectItem(j, "bri");
  if (cJSON_IsBool(on)) {
    bool want = cJSON_IsTrue(on);
    // con pulsanti on/off distinti si preme sempre (risincronizza); con un tasto unico solo se cambia
    if (!toggle || want != d->on) enqueue(d->remote_id, want ? d->on_btn : (d->off_btn ? d->off_btn : d->on_btn), 1);
    d->on = want;
    ok("on", cJSON_CreateBool(want));
    ESP_LOGI(TAG, "'%s' -> %s", d->name.c_str(), want ? "accendi" : "spegni");
  }
  if (cJSON_IsNumber(bri)) {
    int b = bri->valueint < 1 ? 1 : (bri->valueint > 254 ? 254 : bri->valueint);
    int delta = b - d->bri;
    // un passo ogni ~25 punti (10 passi tra 0% e 100%)
    int steps = (abs(delta) + 12) / 25;
    if (steps == 0 && delta != 0) steps = 1;
    if (steps > 10) steps = 10;
    if (!cJSON_IsBool(on) && !d->on) {  // "imposta al 50%" a luce spenta: prima accende
      enqueue(d->remote_id, d->on_btn, 1);
      d->on = true;
    }
    if (delta > 0 && d->up_btn) enqueue(d->remote_id, d->up_btn, steps);
    if (delta < 0 && d->down_btn) enqueue(d->remote_id, d->down_btn, steps);
    d->bri = b;
    ok("bri", cJSON_CreateNumber(b));
    ESP_LOGI(TAG, "'%s' -> luminosità %d%% (%d passi)", d->name.c_str(), b * 100 / 254, (d->up_btn || d->down_btn) ? steps : 0);
  }
  cJSON_Delete(j);
  return send(req, "application/json", print(resp));
}

}  // namespace alexa
