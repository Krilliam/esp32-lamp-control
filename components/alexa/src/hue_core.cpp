// Bridge Philips Hue v1 emulato (stesso approccio di FauxmoESP / emulated_hue di Home Assistant):
// logica comune a ESP32 e Linux. Vedi alexa_hue.cpp (ESP32) e linux/src/alexa_linux.cpp.
#include "alexa/hue_core.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <thread>
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "alexa";

namespace alexa {

HueCore &core() {
  static HueCore c;
  return c;
}

static std::string print(cJSON *o) {
  char *s = cJSON_PrintUnformatted(o);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(o);
  return out;
}

static int num(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItem(o, k);
  return cJSON_IsNumber(v) ? v->valueint : 0;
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

void HueCore::init(hub::Hub *hub, hub::IKeyValueStore *store, const uint8_t mac[6], Enqueue enqueue) {
  hub_ = hub;
  store_ = store;
  enqueue_ = std::move(enqueue);
  memcpy(mac_, mac, 6);
  snprintf(mac_hex_, sizeof(mac_hex_), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  std::string js;
  if (store->get("alexa", js)) {
    cJSON *o = cJSON_Parse(js.c_str());
    std::string err;
    bool en;
    std::vector<Device> devs;
    if (o && parse_config(o, en, devs, err)) {
      enabled_ = en;
      devices_ = devs;
    }
    cJSON_Delete(o);
  }
  hub->add_press_listener(
      [this](const hub::Remote &r, const hub::Button &b, const std::string &s) { on_press(r, b, s); });
  ESP_LOGI(TAG, "Alexa (bridge Hue emulato): %s, %u dispositivi", enabled_ ? "attivo" : "disattivo",
           (unsigned) devices_.size());
}

Device *HueCore::find(int id) {
  for (auto &d : devices_)
    if (d.id == id) return &d;
  return nullptr;
}

cJSON *HueCore::config_obj() {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "enabled", enabled_);
  cJSON *arr = cJSON_AddArrayToObject(o, "devices");
  for (auto &d : devices_) {
    cJSON *x = cJSON_CreateObject();
    cJSON_AddNumberToObject(x, "id", d.id);
    cJSON_AddStringToObject(x, "name", d.name.c_str());
    cJSON_AddNumberToObject(x, "remote_id", d.remote_id);
    cJSON_AddNumberToObject(x, "on", d.on_btn);
    cJSON_AddNumberToObject(x, "off", d.off_btn);
    cJSON_AddNumberToObject(x, "up", d.up_btn);
    cJSON_AddNumberToObject(x, "down", d.down_btn);
    cJSON_AddBoolToObject(x, "state_on", d.on);
    cJSON_AddNumberToObject(x, "state_bri", d.bri);
    cJSON_AddItemToArray(arr, x);
  }
  return o;
}

std::string HueCore::config_json() {
  std::lock_guard<std::mutex> l(mtx_);
  return print(config_obj());
}

bool HueCore::set_config(const cJSON *body, std::string &err) {
  bool en;
  std::vector<Device> devs;
  if (!parse_config(body, en, devs, err)) return false;
  for (auto &d : devs)
    for (int b : {d.on_btn, d.off_btn, d.up_btn, d.down_btn})
      if (b && !hub_->has_button(d.remote_id, b)) {
        err = "\"" + d.name + "\": pulsante inesistente nel telecomando scelto";
        return false;
      }
  std::lock_guard<std::mutex> l(mtx_);
  for (auto &d : devs)  // conserva lo stato dei dispositivi esistenti
    if (Device *old = find(d.id)) {
      d.on = old->on;
      d.bri = old->bri;
    }
  enabled_ = en;
  devices_ = devs;
  cJSON *o = config_obj();
  // lo stato non va salvato
  const cJSON *it;
  cJSON_ArrayForEach(it, cJSON_GetObjectItem(o, "devices")) {
    cJSON_DeleteItemFromObject((cJSON *) it, "state_on");
    cJSON_DeleteItemFromObject((cJSON *) it, "state_bri");
  }
  store_->set("alexa", print(o));
  ESP_LOGI(TAG, "configurazione salvata: %s, %u dispositivi", en ? "attivo" : "disattivo", (unsigned) devs.size());
  return true;
}

// ------------------------------------------------------------------ esecuzione

void HueCore::enqueue(int rid, int bid, int times) {
  if (!bid || times <= 0 || !enqueue_) return;
  Action a;
  a.remote_id = rid;
  a.button_id = bid;
  a.times = times;
  enqueue_(a);
}

void HueCore::run_action(const Action &a) {
  for (int i = 0; i < a.times; ++i) {
    std::string err;
    int waited = 0;
    hub::PressStatus st;
    while ((st = hub_->press(a.remote_id, a.button_id, "alexa", err)) == hub::PressStatus::Busy && waited < 8000) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      waited += 50;
    }
    if (st != hub::PressStatus::Ok) ESP_LOGW(TAG, "pressione fallita: %s", err.c_str());
    while (hub_->radio_busy()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
}

void HueCore::on_press(const hub::Remote &r, const hub::Button &b, const std::string &source) {
  if (source == "alexa") return;  // stato già aggiornato dal comando Alexa
  std::lock_guard<std::mutex> l(mtx_);
  for (auto &d : devices_) {
    if (d.remote_id != r.id) continue;
    bool toggle = !d.off_btn || d.off_btn == d.on_btn;
    if (b.id == d.on_btn)
      d.on = toggle ? !d.on : true;
    else if (b.id == d.off_btn)
      d.on = false;
    else if (b.id == d.up_btn)
      d.on = true;
  }
}

// ------------------------------------------------------------------ SSDP

bool HueCore::is_hue_msearch(const char *buf) {
  if (!strstr(buf, "M-SEARCH")) return false;
  return strcasestr(buf, "ssdp:all") || strcasestr(buf, "upnp:rootdevice") || strcasestr(buf, "device:basic:1");
}

std::string HueCore::ssdp_response(const std::string &ip) const {
  char resp[460];
  snprintf(resp, sizeof(resp),
           "HTTP/1.1 200 OK\r\n"
           "EXT:\r\n"
           "CACHE-CONTROL: max-age=100\r\n"
           "LOCATION: http://%s:80/description.xml\r\n"
           "SERVER: FreeRTOS/6.0.5, UPnP/1.0, IpBridge/1.17.0\r\n"
           "hue-bridgeid: %02X%02X%02XFFFE%02X%02X%02X\r\n"
           "ST: urn:schemas-upnp-org:device:basic:1\r\n"
           "USN: uuid:2f402f80-da50-11e1-9b23-%s::upnp:rootdevice\r\n"
           "\r\n",
           ip.c_str(), mac_[0], mac_[1], mac_[2], mac_[3], mac_[4], mac_[5], mac_hex_);
  return resp;
}

// ------------------------------------------------------------------ API Hue

cJSON *HueCore::light_json(const Device &d) {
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
  snprintf(uid, sizeof(uid), "%02x:%02x:%02x:%02x:%02x:%02x:00:%02x-0b", mac_[0], mac_[1], mac_[2], mac_[3], mac_[4],
           mac_[5], d.id & 0xFF);
  cJSON_AddStringToObject(o, "uniqueid", uid);
  cJSON_AddStringToObject(o, "swversion", "1.46.13_r26312");
  return o;
}

cJSON *HueCore::lights_json() {
  cJSON *o = cJSON_CreateObject();
  for (auto &d : devices_) cJSON_AddItemToObject(o, std::to_string(d.id).c_str(), light_json(d));
  return o;
}

std::string HueCore::hue_error(int type, const std::string &addr, const char *desc) {
  cJSON *arr = cJSON_CreateArray();
  cJSON *e = cJSON_CreateObject();
  cJSON *ed = cJSON_AddObjectToObject(e, "error");
  cJSON_AddNumberToObject(ed, "type", type);
  cJSON_AddStringToObject(ed, "address", addr.c_str());
  cJSON_AddStringToObject(ed, "description", desc);
  cJSON_AddItemToArray(arr, e);
  return print(arr);
}

std::string HueCore::description_xml(const std::string &ip) {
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
           ip.c_str(), ip.c_str(), mac_hex_, mac_hex_);
  ESP_LOGI(TAG, "description.xml richiesto (scoperta Alexa in corso)");
  return xml;
}

std::string HueCore::register_response(const std::string &body) {
  ESP_LOGI(TAG, "registrazione utente Hue: %s", body.c_str());
  return "[{\"success\":{\"username\":\"lampadehubalexa0000000000000000\"}}]";
}

// "/api/<u>/lights/<id>/state" -> {"<u>","lights","<id>","state"}
static int split_path(const std::string &uri, std::string parts[5]) {
  size_t start = uri.rfind("/api/", 0) == 0 ? 5 : std::string::npos;
  if (start == std::string::npos) return 0;
  std::string p = uri.substr(start);
  size_t q = p.find('?');
  if (q != std::string::npos) p = p.substr(0, q);
  int n = 0;
  size_t pos = 0;
  while (n < 5 && pos < p.size()) {
    size_t s = p.find('/', pos);
    if (s == std::string::npos) s = p.size();
    if (s > pos) parts[n++] = p.substr(pos, s - pos);
    pos = s + 1;
  }
  return n;
}

std::string HueCore::handle_get(const std::string &uri) {
  std::string parts[5];
  int n = split_path(uri, parts);
  std::lock_guard<std::mutex> l(mtx_);
  if (n == 1) {  // GET /api/<u>: stato completo
    cJSON *o = cJSON_CreateObject();
    cJSON_AddItemToObject(o, "lights", lights_json());
    cJSON_AddObjectToObject(o, "groups");
    cJSON_AddObjectToObject(o, "config");
    return print(o);
  }
  if (n == 2 && parts[1] == "lights") return print(lights_json());
  if (n == 3 && parts[1] == "lights") {
    Device *d = find(atoi(parts[2].c_str()));
    if (d) return print(light_json(*d));
    return hue_error(3, uri, "resource not available");
  }
  return hue_error(4, uri, "method not available");
}

std::string HueCore::handle_put(const std::string &uri, const std::string &body) {
  std::string parts[5];
  int n = split_path(uri, parts);
  if (n != 4 || parts[1] != "lights" || parts[3] != "state") return hue_error(4, uri, "method not available");
  cJSON *j = cJSON_Parse(body.c_str());
  if (!j) return hue_error(2, uri, "body contains invalid json");

  std::lock_guard<std::mutex> l(mtx_);
  int id = atoi(parts[2].c_str());
  Device *d = find(id);
  if (!d) {
    cJSON_Delete(j);
    return hue_error(3, uri, "resource not available");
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
    int steps = (abs(delta) + 12) / 25;  // un passo ogni ~25 punti (10 passi da 0 a 100%)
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
    ESP_LOGI(TAG, "'%s' -> luminosità %d%%", d->name.c_str(), b * 100 / 254);
  }
  cJSON_Delete(j);
  return print(resp);
}

}  // namespace alexa
