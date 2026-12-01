#include "hub/hub.h"

#include <algorithm>
#include <ctime>
#include "cJSON.h"
#include "drivers/fanlamp_driver.h"
#include "drivers/raw_driver.h"
#include "hub/random.h"
#include "protocols/fanlamp.h"
#include "esp_log.h"
#include "protocols/adv.h"
#include "protocols/text.h"

static const char *TAG = "hub";

namespace hub {

using Lock = std::lock_guard<std::recursive_mutex>;

static constexpr int64_t LEARN_TIMEOUT_MS = 20000;
static constexpr int64_t LEARN_END_GAP_MS = 300;    // fine raffica
static constexpr int64_t LEARN_MAX_BURST_MS = 3000;
static constexpr int64_t SAME_PRESS_MS = 600;       // stesso pulsante entro 600 ms = stessa pressione
static constexpr int64_t LAST_SAVE_DELAY_MS = 30000;

static std::string print(cJSON *o) {
  char *s = cJSON_PrintUnformatted(o);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(o);
  return out;
}

// Chiave della voce "rilevati" corrispondente a un telecomando salvato (stesso formato dei driver)
static std::string remote_key(const Remote &r) {
  if (r.protocol == "fanlamp") {
    char k[96];
    snprintf(k, sizeof(k), "fanlamp:%s:%08lX:%u", r.codec.c_str(), (unsigned long) r.fl_id, r.fl_index);
    return k;
  }
  return r.has_addr ? "raw:" + r.addr.str() : "";
}

static int64_t epoch_now() {
  time_t t = time(nullptr);
  return t > 1700000000 ? (int64_t) t : 0;  // 0 se l'ora non è sincronizzata
}

const char *press_status_text(PressStatus s) {
  switch (s) {
    case PressStatus::Ok: return "ok";
    case PressStatus::NotFound: return "not_found";
    case PressStatus::Busy: return "busy";
    default: return "error";
  }
}

static uint32_t default_random() { return (uint32_t) rand() ^ ((uint32_t) rand() << 16); }
uint32_t (*random32)() = default_random;

Hub::Hub(IRadio &radio, IKeyValueStore &store, Clock clock) : radio_(radio), store_(store), clock_(std::move(clock)) {
  // L'ordine conta: prima i protocolli riconoscibili, "raw" accetta qualunque advertising non connettibile
  drivers_.emplace_back(new FanlampDriver());
  drivers_.emplace_back(new RawDriver());
}

Hub::~Hub() = default;

ProtocolDriver *Hub::driver(const std::string &protocol) {
  for (auto &d : drivers_)
    if (protocol == d->name()) return d.get();
  return nullptr;
}

Remote *Hub::find(int id) {
  for (auto &r : remotes_)
    if (r.id == id) return &r;
  return nullptr;
}

bool Hub::name_taken(const std::string &slug, int except_id) {
  for (auto &r : remotes_)
    if (r.id != except_id && r.slug == slug) return true;
  return false;
}

// ------------------------------------------------------------------ persistenza

void Hub::begin() {
  Lock l(mtx_);
  std::string meta;
  remotes_.clear();
  if (store_.get("meta", meta)) {
    cJSON *m = cJSON_Parse(meta.c_str());
    if (m) {
      const cJSON *n = cJSON_GetObjectItem(m, "next");
      if (cJSON_IsNumber(n)) next_id_ = n->valueint;
      const cJSON *it;
      cJSON_ArrayForEach(it, cJSON_GetObjectItem(m, "order")) {
        if (!cJSON_IsNumber(it)) continue;
        std::string js, err;
        if (!store_.get("r" + std::to_string(it->valueint), js)) {
          ESP_LOGW(TAG, "telecomando %d mancante in NVS", it->valueint);
          continue;
        }
        cJSON *o = cJSON_Parse(js.c_str());
        Remote r;
        if (o && remote_from_json(o, r, err)) {
          r.id = it->valueint;
          remotes_.push_back(r);
          if (r.id >= next_id_) next_id_ = r.id + 1;
        } else {
          ESP_LOGE(TAG, "telecomando %d non valido: %s", it->valueint, err.c_str());
        }
        cJSON_Delete(o);
      }
      cJSON_Delete(m);
    }
  }
  load_last();
  // La versione del 30/11 assegnava in automatico un ID (primi 5 byte) ai telecomandi raw: era sbagliato
  // per i telecomandi a più zone. Una sola volta: rimuove quei filtri (restano possibili a mano).
  std::string fixed;
  if (!store_.get("idfix", fixed)) {
    for (auto &r : remotes_)
      if (r.protocol == "raw" && r.raw_id.size() == 10) {
        ESP_LOGI(TAG, "telecomando '%s': rimosso il filtro ID automatico %s", r.name.c_str(), r.raw_id.c_str());
        r.raw_id.clear();
        save_remote(r);
      }
    store_.set("idfix", "1");
  }
  // remote_v4 (telecomandi GM-2.4G): l'indirizzo sorgente è fisso, la lampada potrebbe controllarlo
  std::string rv4;
  if (!store_.get("rv4clone", rv4)) {
    for (auto &r : remotes_)
      if (r.protocol == "fanlamp" && r.codec == "remote_v4" && r.has_addr && !r.clone_addr) {
        r.clone_addr = true;
        save_remote(r);
        ESP_LOGI(TAG, "telecomando '%s': trasmissione con l'indirizzo originale %s", r.name.c_str(), r.addr.str().c_str());
      }
    store_.set("rv4clone", "1");
  }
  ESP_LOGI(TAG, "caricati %u telecomandi", (unsigned) remotes_.size());
  for (auto &r : remotes_)
    ESP_LOGI(TAG, "  [%d] '%s' (%s) %s, %u pulsanti", r.id, r.name.c_str(), r.protocol.c_str(),
             r.has_addr ? r.addr.str().c_str() : "", (unsigned) r.buttons.size());
}

void Hub::save_remote(const Remote &r) {
  std::string s = print(remote_to_json(r, false));
  if (!store_.set("r" + std::to_string(r.id), s)) ESP_LOGE(TAG, "salvataggio telecomando %d fallito", r.id);
}

void Hub::save_meta() {
  cJSON *m = cJSON_CreateObject();
  cJSON_AddNumberToObject(m, "next", next_id_);
  cJSON *o = cJSON_AddArrayToObject(m, "order");
  for (auto &r : remotes_) cJSON_AddItemToArray(o, cJSON_CreateNumber(r.id));
  store_.set("meta", print(m));
}

void Hub::save_last() {
  cJSON *o = cJSON_CreateObject();
  for (auto &r : remotes_) {
    if (!r.last.button_id && r.protocol != "fanlamp") continue;
    cJSON *l = cJSON_AddObjectToObject(o, std::to_string(r.id).c_str());
    // contatore dei pacchetti fanlamp/remote_v4: deve sopravvivere ai riavvii (la lampada scarta i contatori vecchi)
    if (r.protocol == "fanlamp") cJSON_AddNumberToObject(l, "c", r.tx_count);
    if (!r.last.button_id) continue;
    cJSON_AddNumberToObject(l, "b", r.last.button_id);
    cJSON_AddStringToObject(l, "s", r.last.source.c_str());
    cJSON_AddNumberToObject(l, "t", (double) r.last.epoch);
  }
  store_.set("last", print(o));
  last_dirty_ = false;
  last_saved_ms_ = clock_();
}

void Hub::load_last() {
  std::string s;
  if (!store_.get("last", s)) return;
  cJSON *o = cJSON_Parse(s.c_str());
  for (auto &r : remotes_) {
    const cJSON *l = cJSON_GetObjectItem(o, std::to_string(r.id).c_str());
    if (!l) continue;
    const cJSON *cnt = cJSON_GetObjectItem(l, "c");
    if (cJSON_IsNumber(cnt)) r.tx_count = (uint8_t) cnt->valueint;
    Button *b = r.find_button(cJSON_GetObjectItem(l, "b") ? cJSON_GetObjectItem(l, "b")->valueint : 0);
    if (!b) continue;
    r.last.button_id = b->id;
    r.last.button = b->name;
    const char *src = cJSON_GetStringValue(cJSON_GetObjectItem(l, "s"));
    r.last.source = src ? src : "";
    const cJSON *t = cJSON_GetObjectItem(l, "t");
    r.last.epoch = cJSON_IsNumber(t) ? (int64_t) t->valuedouble : 0;
    r.last.uptime_ms = 0;
  }
  cJSON_Delete(o);
}

// ------------------------------------------------------------------ ricezione

void Hub::process_adv(const AdvPacket &p) {
  Lock l(mtx_);
  adv_count_++;
  Recognition rec;
  ProtocolDriver *drv = nullptr;
  for (auto &d : drivers_)
    if (d->recognise(p, rec)) {
      drv = d.get();
      break;
    }
  if (!drv) return;

  // Appartiene a un telecomando salvato?
  // (un telecomando con ID specifico vince su uno salvato con il solo indirizzo)
  Remote *owner = nullptr;
  for (auto &r : remotes_) {
    ProtocolDriver *rd = driver(r.protocol);
    if (rd && rd->belongs(r, p, rec)) {
      if (!owner || (owner->raw_id.empty() && !r.raw_id.empty())) owner = &r;
      if (!r.raw_id.empty() || r.protocol != "raw") break;
    }
  }

  bool new_press = false;
  Detected *e = detector_.update(rec.key, rec.protocol, p, &new_press);
  e->summary = rec.summary;
  e->saved_remote = owner ? owner->id : 0;

  // Diagnostica: registra le raffiche della sorgente osservata
  if (!diag_key_.empty() && rec.key == diag_key_) {
    if (diag_.empty() || p.t_ms - diag_.back().last_ms > Detector::PRESS_GAP_MS) {
      if (diag_.size() >= 30) diag_.erase(diag_.begin());
      diag_.emplace_back();
      diag_.back().t_ms = p.t_ms;
      diag_.back().decoded = rec.summary;
    }
    auto &b = diag_.back();
    b.packets++;
    b.last_ms = p.t_ms;
    b.rssi = p.rssi;
    bool dup = false;
    for (auto &f : b.frames)
      if (f.size() == p.len && memcmp(f.data(), p.data, p.len) == 0) dup = true;
    if (!dup && b.frames.size() < 4) b.frames.emplace_back(p.data, p.data + p.len);
  }

  // Apprendimento in corso per questo telecomando? Un telecomando FanLamp "virtuale" (abbinato
  // dall'ESP32) può imparare i comandi da qualunque telecomando/app FanLamp.
  bool learning = learn_.phase == Learn::Waiting || learn_.phase == Learn::Capturing;
  bool for_learn = false;
  if (learning) {
    Remote *lr = find(learn_.rid);
    ProtocolDriver *ld = lr ? driver(lr->protocol) : nullptr;
    for_learn = ld && ld->belongs(*lr, p, rec);
    if (!for_learn && lr && rec.protocol == "fanlamp") for_learn = lr->protocol == "fanlamp" && lr->fl_virtual;
  }
  if (for_learn) {
    if (learn_.phase == Learn::Waiting) {
      // Inizia solo con una raffica NUOVA (evita la coda di una pressione precedente)
      if (p.t_ms - learn_.prev_ms > Detector::PRESS_GAP_MS && p.t_ms >= learn_.start_ms) {
        learn_.phase = Learn::Capturing;
        learn_.cap = Capture();
        learn_.cap.first = rec;
        learn_.cap.first_ms = p.t_ms;
        ESP_LOGI(TAG, "apprendimento: raffica iniziata (%s)", proto::to_hex(p.data, p.len).c_str());
      }
      learn_.prev_ms = p.t_ms;
    }
    if (learn_.phase == Learn::Capturing) {
      auto &c = learn_.cap;
      c.packets++;
      c.last_ms = p.t_ms;
      bool dup = false;
      for (auto &f : c.frames)
        if (f.len == p.len && memcmp(f.data, p.data, p.len) == 0) dup = true;
      if (!dup && c.frames.size() < 4) c.frames.push_back(p);
      learn_.prev_ms = p.t_ms;
    }
    return;  // durante l'apprendimento non aggiorniamo "ultimo pulsante"
  }

  // Contatore: segue quello del telecomando fisico, così il prossimo invio dell'hub è sempre "più nuovo"
  if (owner && owner->protocol == "fanlamp" && rec.protocol == "fanlamp" && owner->tx_count != rec.fl_tx_count) {
    owner->tx_count = rec.fl_tx_count;
    last_dirty_ = true;
  }

  // Ultimo pulsante premuto sul telecomando fisico
  if (owner) {
    ProtocolDriver *rd = driver(owner->protocol);
    int bid = rd->identify_button(*owner, p, rec);
    bool same = bid == owner->last_rx_button && p.t_ms - owner->last_rx_ms < SAME_PRESS_MS;
    owner->last_rx_ms = p.t_ms;
    if (bid) {
      owner->last_rx_button = bid;
      if (!same) {
        Button *b = owner->find_button(bid);
        if (b) record_press(*owner, *b, "physical");
      }
    }
  }
}

void Hub::record_press(Remote &r, Button &b, const std::string &source) {
  r.last.button_id = b.id;
  r.last.button = b.name;
  r.last.source = source;
  r.last.uptime_ms = clock_();
  r.last.epoch = epoch_now();
  last_dirty_ = true;
  ESP_LOGI(TAG, "pulsante '%s' / '%s' premuto (%s)", r.name.c_str(), b.name.c_str(), source.c_str());
  for (auto &l : listeners_) l(r, b, source);
}

bool Hub::has_button(int rid, int bid) {
  Lock l(mtx_);
  Remote *r = find(rid);
  return r && r->find_button(bid);
}

void Hub::add_press_listener(PressListener l) {
  Lock lk(mtx_);
  listeners_.push_back(std::move(l));
}

void Hub::tick() {
  Lock l(mtx_);
  int64_t now = clock_();
  if (learn_.phase == Learn::Waiting && now - learn_.start_ms > LEARN_TIMEOUT_MS) {
    learn_.phase = Learn::Timeout;
    learn_.msg = "nessun pacchetto ricevuto dal telecomando entro 20 s";
    ESP_LOGW(TAG, "apprendimento: timeout");
  }
  if (learn_.phase == Learn::Capturing &&
      (now - learn_.cap.last_ms > LEARN_END_GAP_MS || now - learn_.cap.first_ms > LEARN_MAX_BURST_MS))
    finish_learn();
  if (last_dirty_ && now - last_saved_ms_ > LAST_SAVE_DELAY_MS) save_last();
}

// ------------------------------------------------------------------ rilevati

std::string Hub::detected_json(bool all) {
  Lock l(mtx_);
  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "detected");
  detector_.to_json(arr, clock_(), all);
  cJSON_AddNumberToObject(root, "adv_count", adv_count_);
  return print(root);
}

void Hub::clear_detected() {
  Lock l(mtx_);
  detector_.clear();
}

// ------------------------------------------------------------------ telecomandi

std::string Hub::remotes_json(bool full) {
  Lock l(mtx_);
  int64_t now = clock_();
  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "remotes");
  for (auto &r : remotes_) {
    if (full) {
      cJSON *o = remote_to_json(r, true);
      cJSON_AddStringToObject(o, "key", remote_key(r).c_str());
      if (r.last_rx_ms) cJSON_AddNumberToObject(o, "rx_age_ms", (double) (now - r.last_rx_ms));
      cJSON_AddItemToArray(arr, o);
      continue;
    }
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "name", r.name.c_str());
    cJSON_AddStringToObject(o, "slug", r.slug.c_str());
    cJSON_AddStringToObject(o, "protocol", r.protocol.c_str());
    cJSON *bs = cJSON_AddArrayToObject(o, "buttons");
    for (auto &b : r.buttons) {
      cJSON *bo = cJSON_CreateObject();
      cJSON_AddStringToObject(bo, "name", b.name.c_str());
      cJSON_AddStringToObject(bo, "slug", b.slug.c_str());
      cJSON_AddItemToArray(bs, bo);
    }
    if (r.last.button_id) {
      cJSON *lo = cJSON_AddObjectToObject(o, "last");
      cJSON_AddStringToObject(lo, "button", r.last.button.c_str());
      cJSON_AddStringToObject(lo, "source", r.last.source.c_str());
      if (r.last.uptime_ms) cJSON_AddNumberToObject(lo, "age_s", (double) ((now - r.last.uptime_ms) / 1000));
      if (r.last.epoch) cJSON_AddNumberToObject(lo, "epoch", (double) r.last.epoch);
    }
    cJSON_AddItemToArray(arr, o);
  }
  cJSON_AddBoolToObject(root, "busy", radio_.busy());
  return print(root);
}

std::string Hub::remote_json(int id) {
  Lock l(mtx_);
  Remote *r = find(id);
  if (!r) return "";
  return print(remote_to_json(*r, true));
}

int Hub::create_remote_from_detected(const std::string &key, const std::string &name, std::string &err) {
  Lock l(mtx_);
  Detected *d = nullptr;
  for (auto &e : detector_.entries())
    if (e.key == key) d = &e;
  if (!d) {
    err = "dispositivo non più presente nell'elenco dei rilevati";
    return 0;
  }
  if (name.empty()) {
    err = "nome mancante";
    return 0;
  }
  std::string slug = proto::slugify(name);
  if (slug.empty() || name_taken(slug, 0)) {
    err = "nome vuoto o già usato";
    return 0;
  }
  // Ricostruisce il pacchetto e lo fa riconoscere al driver del protocollo
  AdvPacket p;
  p.addr = d->addr;
  p.addr_type = d->addr_type;
  p.evt_type = d->evt_type;
  p.len = d->len;
  memcpy(p.data, d->data, d->len);
  ProtocolDriver *drv = driver(d->protocol);
  Recognition rec;
  if (!drv || !drv->recognise(p, rec)) {
    err = "protocollo non riconosciuto";
    return 0;
  }
  Remote r;
  r.id = next_id_++;
  r.name = name;
  r.slug = slug;
  drv->init_remote(r, p, rec);
  remotes_.push_back(r);
  d->saved_remote = r.id;
  save_remote(r);
  save_meta();
  ESP_LOGI(TAG, "salvato telecomando [%d] '%s' (%s %s)", r.id, r.name.c_str(), r.protocol.c_str(),
           r.has_addr ? r.addr.str().c_str() : "");
  return r.id;
}

int Hub::create_remote(const cJSON *body, std::string &err) {
  Lock l(mtx_);
  Remote r;
  if (!remote_from_json(body, r, err)) return 0;
  if (name_taken(r.slug, 0)) {
    err = "nome già usato";
    return 0;
  }
  if (!driver(r.protocol)) {
    err = "protocollo non supportato";
    return 0;
  }
  r.id = next_id_++;
  remotes_.push_back(r);
  save_remote(r);
  save_meta();
  return r.id;
}

bool Hub::update_remote(int id, const cJSON *body, std::string &err) {
  Lock l(mtx_);
  Remote *r = find(id);
  if (!r) {
    err = "telecomando non trovato";
    return false;
  }
  Remote nr = *r;
  const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(body, "name"));
  if (name) {
    std::string slug = proto::slugify(name);
    if (slug.empty() || name_taken(slug, id)) {
      err = "nome vuoto o già usato";
      return false;
    }
    nr.name = name;
    nr.slug = slug;
  }
  const char *addr = cJSON_GetStringValue(cJSON_GetObjectItem(body, "address"));
  if (addr) {
    if (!BdAddr::parse(addr, nr.addr)) {
      err = "indirizzo non valido";
      return false;
    }
    nr.has_addr = true;
  }
  const char *at = cJSON_GetStringValue(cJSON_GetObjectItem(body, "addr_type"));
  if (at) nr.addr_type = strcmp(at, "public") == 0 ? AddrType::Public : AddrType::Random;
  const cJSON *ca = cJSON_GetObjectItem(body, "clone_addr");
  if (cJSON_IsBool(ca)) nr.clone_addr = cJSON_IsTrue(ca);
  const cJSON *tx = cJSON_GetObjectItem(body, "tx");
  if (cJSON_IsObject(tx)) nr.tx.from_json(tx);
  const cJSON *p = cJSON_GetObjectItem(body, "params");
  if (cJSON_IsObject(p)) {
    const char *c = cJSON_GetStringValue(cJSON_GetObjectItem(p, "company"));
    if (c) {
      nr.has_company = *c != 0;
      nr.company = (uint16_t) strtoul(c, nullptr, 16);
    }
    const char *idp = cJSON_GetStringValue(cJSON_GetObjectItem(p, "id_prefix"));
    if (idp && nr.protocol == "raw") {
      proto::Bytes x;
      if (*idp && !proto::from_hex(idp, x)) {
        err = "ID telecomando non valido (hex)";
        return false;
      }
      nr.raw_id = proto::to_hex(x);
    }
    const char *codec = cJSON_GetStringValue(cJSON_GetObjectItem(p, "codec"));
    if (codec && nr.protocol == "fanlamp") nr.codec = codec;
    const char *fid = cJSON_GetStringValue(cJSON_GetObjectItem(p, "id"));
    if (fid) nr.fl_id = (uint32_t) strtoul(fid, nullptr, 0);
    const cJSON *idx = cJSON_GetObjectItem(p, "index");
    if (cJSON_IsNumber(idx)) nr.fl_index = (uint8_t) idx->valueint;
  }
  *r = nr;
  save_remote(*r);
  return true;
}

bool Hub::delete_remote(int id) {
  Lock l(mtx_);
  auto it = std::find_if(remotes_.begin(), remotes_.end(), [&](const Remote &r) { return r.id == id; });
  if (it == remotes_.end()) return false;
  ESP_LOGI(TAG, "eliminato telecomando [%d] '%s'", id, it->name.c_str());
  remotes_.erase(it);
  store_.erase("r" + std::to_string(id));
  save_meta();
  for (auto &e : detector_.entries())
    if (e.saved_remote == id) e.saved_remote = 0;
  if (learn_.rid == id) learn_.phase = Learn::Idle;
  return true;
}

bool Hub::reorder_remotes(const std::vector<int> &ids) {
  Lock l(mtx_);
  std::vector<Remote> out;
  for (int id : ids) {
    auto it = std::find_if(remotes_.begin(), remotes_.end(), [&](const Remote &r) { return r.id == id; });
    if (it != remotes_.end()) {
      out.push_back(*it);
      remotes_.erase(it);
    }
  }
  for (auto &r : remotes_) out.push_back(r);  // quelli non elencati in fondo
  remotes_ = out;
  save_meta();
  return true;
}

// ------------------------------------------------------------------ pulsanti

static bool button_name_taken(const Remote &r, const std::string &slug, int except) {
  for (auto &b : r.buttons)
    if (b.id != except && b.slug == slug) return true;
  return false;
}

static bool apply_button_fields(Remote &r, Button &b, const cJSON *body, std::string &err) {
  const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(body, "name"));
  if (name) {
    std::string slug = proto::slugify(name);
    if (slug.empty() || button_name_taken(r, slug, b.id)) {
      err = "nome del pulsante vuoto o già usato in questo telecomando";
      return false;
    }
    b.name = name;
    b.slug = slug;
  }
  const cJSON *tx = cJSON_GetObjectItem(body, "tx");
  if (cJSON_IsObject(tx)) b.tx.from_json(tx);
  const cJSON *d = cJSON_GetObjectItem(body, "data");
  if (cJSON_IsObject(d)) {
    const char *adv = cJSON_GetStringValue(cJSON_GetObjectItem(d, "adv"));
    if (adv) {
      proto::Bytes x;
      if (!proto::from_hex(adv, x) || x.empty() || x.size() > 31) {
        err = "adv non valido (hex, max 31 byte)";
        return false;
      }
      b.frames = {x};
    }
    const cJSON *c = cJSON_GetObjectItem(d, "cmd");
    if (cJSON_IsNumber(c)) {
      b.has_cmd = true;
      b.cmd.cmd = (uint8_t) c->valueint;
      const cJSON *pa = cJSON_GetObjectItem(d, "param");
      b.cmd.param = cJSON_IsNumber(pa) ? (uint8_t) pa->valueint : 0;
      const cJSON *a = cJSON_GetObjectItem(d, "args");
      for (int i = 0; i < 4; ++i) {
        const cJSON *ai = cJSON_IsArray(a) ? cJSON_GetArrayItem(a, i) : nullptr;
        b.cmd.args[i] = cJSON_IsNumber(ai) ? (uint8_t) ai->valueint : 0;
      }
    }
  }
  return true;
}

int Hub::add_button(int rid, const cJSON *body, std::string &err) {
  Lock l(mtx_);
  Remote *r = find(rid);
  if (!r) {
    err = "telecomando non trovato";
    return 0;
  }
  Button b;
  b.id = r->next_button_id();
  if (!cJSON_GetStringValue(cJSON_GetObjectItem(body, "name"))) {
    err = "nome mancante";
    return 0;
  }
  if (!apply_button_fields(*r, b, body, err)) return 0;
  if (b.frames.empty() && !b.has_cmd) {
    err = "dati del pulsante mancanti (usa l'apprendimento)";
    return 0;
  }
  r->buttons.push_back(b);
  save_remote(*r);
  return b.id;
}

bool Hub::update_button(int rid, int bid, const cJSON *body, std::string &err) {
  Lock l(mtx_);
  Remote *r = find(rid);
  Button *b = r ? r->find_button(bid) : nullptr;
  if (!b) {
    err = "pulsante non trovato";
    return false;
  }
  Button nb = *b;
  if (!apply_button_fields(*r, nb, body, err)) return false;
  *b = nb;
  if (r->last.button_id == bid) r->last.button = b->name;
  save_remote(*r);
  return true;
}

bool Hub::delete_button(int rid, int bid) {
  Lock l(mtx_);
  Remote *r = find(rid);
  if (!r) return false;
  auto it = std::find_if(r->buttons.begin(), r->buttons.end(), [&](const Button &b) { return b.id == bid; });
  if (it == r->buttons.end()) return false;
  r->buttons.erase(it);
  if (r->last.button_id == bid) r->last = LastPress();
  save_remote(*r);
  return true;
}

bool Hub::reorder_buttons(int rid, const std::vector<int> &ids) {
  Lock l(mtx_);
  Remote *r = find(rid);
  if (!r) return false;
  std::vector<Button> out;
  for (int id : ids) {
    auto it = std::find_if(r->buttons.begin(), r->buttons.end(), [&](const Button &b) { return b.id == id; });
    if (it != r->buttons.end()) {
      out.push_back(*it);
      r->buttons.erase(it);
    }
  }
  for (auto &b : r->buttons) out.push_back(b);
  r->buttons = out;
  save_remote(*r);
  return true;
}

// ------------------------------------------------------------------ apprendimento

bool Hub::learn_start(int rid, int bid, const std::string &name, std::string &err) {
  Lock l(mtx_);
  Remote *r = find(rid);
  if (!r) {
    err = "telecomando non trovato";
    return false;
  }
  if (bid && !r->find_button(bid)) {
    err = "pulsante non trovato";
    return false;
  }
  if (!bid) {
    std::string slug = proto::slugify(name);
    if (slug.empty() || button_name_taken(*r, slug, 0)) {
      err = "nome del pulsante vuoto o già usato";
      return false;
    }
  }
  learn_ = Learn();
  learn_.phase = Learn::Waiting;
  learn_.rid = rid;
  learn_.bid = bid;
  learn_.name = name;
  learn_.start_ms = clock_();
  learn_.prev_ms = r->last_rx_ms;
  static uint32_t seq = 0;
  learn_.seq = ++seq;
  ESP_LOGI(TAG, "apprendimento avviato: '%s' / '%s' — premi il tasto sul telecomando", r->name.c_str(),
           bid ? r->find_button(bid)->name.c_str() : name.c_str());
  return true;
}

void Hub::finish_learn() {
  Remote *r = find(learn_.rid);
  ProtocolDriver *d = r ? driver(r->protocol) : nullptr;
  if (!r || !d) {
    learn_.phase = Learn::Failed;
    learn_.msg = "telecomando non più presente";
    return;
  }
  Button nb;
  Button *existing = learn_.bid ? r->find_button(learn_.bid) : nullptr;
  if (existing) {
    nb = *existing;
  } else {
    nb.id = r->next_button_id();
    nb.name = learn_.name;
    nb.slug = proto::slugify(learn_.name);
  }
  std::string err;
  if (!d->learn(*r, learn_.cap, nb, err)) {
    learn_.phase = Learn::Failed;
    learn_.msg = err;
    ESP_LOGW(TAG, "apprendimento fallito: %s", err.c_str());
    return;
  }
  if (existing)
    *existing = nb;
  else
    r->buttons.push_back(nb);
  save_remote(*r);
  learn_.phase = Learn::Done;
  learn_.result_bid = nb.id;
  char msg[160];
  snprintf(msg, sizeof(msg), "%u pacchetti in %lld ms, %u payload distinti", (unsigned) learn_.cap.packets,
           (long long) (learn_.cap.last_ms - learn_.cap.first_ms), (unsigned) learn_.cap.frames.size());
  learn_.msg = msg;
  ESP_LOGI(TAG, "pulsante '%s' appreso: %s", nb.name.c_str(), msg);
  for (auto &f : learn_.cap.frames) ESP_LOGI(TAG, "   frame %s", proto::to_hex(f.data, f.len).c_str());
}

std::string Hub::learn_status_json() {
  Lock l(mtx_);
  static const char *names[] = {"idle", "waiting", "capturing", "done", "timeout", "failed"};
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "phase", names[learn_.phase]);
  cJSON_AddNumberToObject(o, "seq", learn_.seq);
  cJSON_AddNumberToObject(o, "remote_id", learn_.rid);
  cJSON_AddNumberToObject(o, "button_id", learn_.result_bid ? learn_.result_bid : learn_.bid);
  cJSON_AddStringToObject(o, "name", learn_.name.c_str());
  cJSON_AddStringToObject(o, "message", learn_.msg.c_str());
  if (learn_.phase == Learn::Waiting)
    cJSON_AddNumberToObject(o, "remaining_ms", (double) (LEARN_TIMEOUT_MS - (clock_() - learn_.start_ms)));
  cJSON_AddNumberToObject(o, "packets", learn_.cap.packets);
  if (!learn_.cap.frames.empty()) {
    cJSON *fr = cJSON_AddArrayToObject(o, "frames");
    for (auto &f : learn_.cap.frames) cJSON_AddItemToArray(fr, cJSON_CreateString(proto::to_hex(f.data, f.len).c_str()));
  }
  if (!learn_.cap.first.summary.empty()) cJSON_AddStringToObject(o, "decoded", learn_.cap.first.summary.c_str());
  return print(o);
}

void Hub::learn_cancel() {
  Lock l(mtx_);
  if (learn_.phase == Learn::Waiting || learn_.phase == Learn::Capturing) ESP_LOGI(TAG, "apprendimento annullato");
  learn_.phase = Learn::Idle;
}

// ------------------------------------------------------------------ trasmissione

PressStatus Hub::press(int rid, int bid, const std::string &source, std::string &err) {
  Lock l(mtx_);
  Remote *r = find(rid);
  Button *b = r ? r->find_button(bid) : nullptr;
  if (!b) {
    err = "pulsante non trovato";
    return PressStatus::NotFound;
  }
  if (radio_.busy()) {
    err = "trasmissione già in corso";
    return PressStatus::Busy;
  }
  ProtocolDriver *d = driver(r->protocol);
  if (!d) {
    err = "protocollo non supportato";
    return PressStatus::Error;
  }
  TxPlan plan;
  if (!d->build(*r, *b, plan, err)) return PressStatus::Error;
  plan.label = r->name + " / " + b->name;
  TxResult tr = radio_.transmit(plan, &err);
  if (tr == TxResult::Busy) {
    err = "trasmissione già in corso";
    return PressStatus::Busy;
  }
  if (tr != TxResult::Queued) return PressStatus::Error;
  record_press(*r, *b, source);
  return PressStatus::Ok;
}

// Risoluzione di un nome: esatto (slug) > parziale univoco. Ritorna l'indice o -1; ambiguous se più parziali.
template <typename T>
static int resolve(const std::vector<T> &items, const std::string &query, bool *ambiguous) {
  std::string q = proto::slugify(query);
  *ambiguous = false;
  if (q.empty()) return -1;
  int partial = -1, partial_count = 0;
  for (size_t i = 0; i < items.size(); ++i) {
    auto m = proto::match_name(q, items[i].slug);
    if (m == proto::NameMatch::Exact) return (int) i;
    if (m == proto::NameMatch::Partial) {
      partial = (int) i;
      partial_count++;
    }
  }
  if (partial_count == 1) return partial;
  if (partial_count > 1) *ambiguous = true;
  return -1;
}

Hub::PressByName Hub::press_by_name(const std::string &remote, const std::string &button, const std::string &source) {
  Lock l(mtx_);
  PressByName res;
  bool amb = false;
  int ri = resolve(remotes_, remote, &amb);
  if (ri < 0) {
    res.error = amb ? "nome del telecomando ambiguo: \"" + remote + "\"" : "telecomando \"" + remote + "\" non trovato";
    for (auto &r : remotes_) res.candidates.push_back(r.name);
    return res;
  }
  Remote &r = remotes_[ri];
  res.remote_found = true;
  res.remote = r.name;
  int bi = resolve(r.buttons, button, &amb);
  if (bi < 0) {
    res.error = amb ? "nome del pulsante ambiguo: \"" + button + "\""
                    : "pulsante \"" + button + "\" non trovato in \"" + r.name + "\"";
    for (auto &b : r.buttons) res.candidates.push_back(b.name);
    return res;
  }
  res.button = r.buttons[bi].name;
  res.status = press(r.id, r.buttons[bi].id, source, res.error);
  return res;
}

// ------------------------------------------------------------------ fanlamp

int Hub::create_virtual_fanlamp(const std::string &name, const std::string &variant, int index, std::string &err) {
  Lock l(mtx_);
  std::string slug = proto::slugify(name);
  if (slug.empty() || name_taken(slug, 0)) {
    err = "nome vuoto o già usato";
    return 0;
  }
  Remote r;
  r.name = name;
  r.slug = slug;
  if (!FanlampDriver::make_virtual(r, variant.empty() ? "fanlamp_pro_v3" : variant, (uint8_t) (index & 0xFF), err))
    return 0;
  for (auto &b : r.buttons) b.slug = proto::slugify(b.name);
  r.id = next_id_++;
  remotes_.push_back(r);
  save_remote(r);
  save_meta();
  ESP_LOGI(TAG, "creato telecomando FanLamp virtuale [%d] '%s' codec %s id 0x%08lX indice %u", r.id, r.name.c_str(),
           r.codec.c_str(), (unsigned long) r.fl_id, r.fl_index);
  return r.id;
}

std::string Hub::fanlamp_info_json(int rid) {
  Lock l(mtx_);
  cJSON *o = cJSON_CreateObject();
  cJSON *vs = cJSON_AddArrayToObject(o, "variants");
  size_t n;
  const proto::fanlamp::Variant *v = proto::fanlamp::variants(&n);
  for (size_t i = 0; i < n; ++i) {
    const proto::fanlamp::Codec *c = proto::fanlamp::find_codec(v[i].codec_id);
    cJSON *vo = cJSON_CreateObject();
    cJSON_AddStringToObject(vo, "name", v[i].name);
    cJSON_AddStringToObject(vo, "label", v[i].label);
    cJSON_AddBoolToObject(vo, "encodable", c && c->encodable);
    cJSON_AddItemToArray(vs, vo);
  }
  Remote *r = find(rid);
  if (r && r->protocol == "fanlamp") {
    cJSON *ps = cJSON_AddArrayToObject(o, "presets");
    for (auto &b : FanlampDriver::presets(*r)) {
      cJSON *bo = button_to_json(*r, b);
      const proto::fanlamp::Variant *var = proto::fanlamp::find_variant(r->codec);
      const proto::fanlamp::Codec *c = proto::fanlamp::find_codec(var ? var->codec_id : r->codec);
      cJSON_AddStringToObject(bo, "cmd_name", c ? proto::fanlamp::cmd_name(*c, b.cmd.cmd) : proto::fanlamp::cmd_name(b.cmd.cmd));
      cJSON_AddItemToArray(ps, bo);
    }
  }
  return print(o);
}

// ------------------------------------------------------------------ diagnostica

void Hub::diag_watch(const std::string &key) {
  Lock l(mtx_);
  diag_key_ = key;
  diag_.clear();
  ESP_LOGI(TAG, "diagnostica: registrazione di %s", key.empty() ? "(nessuno)" : key.c_str());
}

std::string Hub::diag_json() {
  Lock l(mtx_);
  int64_t now = clock_();
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "key", diag_key_.c_str());
  cJSON *arr = cJSON_AddArrayToObject(o, "bursts");
  for (auto &b : diag_) {
    cJSON *bo = cJSON_CreateObject();
    cJSON_AddNumberToObject(bo, "age_ms", (double) (now - b.t_ms));
    cJSON_AddNumberToObject(bo, "duration_ms", (double) (b.last_ms - b.t_ms));
    cJSON_AddNumberToObject(bo, "packets", b.packets);
    cJSON_AddNumberToObject(bo, "rssi", b.rssi);
    if (!b.decoded.empty()) cJSON_AddStringToObject(bo, "decoded", b.decoded.c_str());
    cJSON *fr = cJSON_AddArrayToObject(bo, "frames");
    for (auto &f : b.frames) cJSON_AddItemToArray(fr, cJSON_CreateString(proto::to_hex(f).c_str()));
    cJSON_AddItemToArray(arr, bo);
  }
  return print(o);
}

PressStatus Hub::diag_send(const cJSON *body, std::string &err) {
  Lock l(mtx_);
  const char *adv = cJSON_GetStringValue(cJSON_GetObjectItem(body, "adv"));
  proto::Bytes data;
  if (!adv || !proto::from_hex(adv, data) || data.empty() || data.size() > 31) {
    err = "adv mancante o non valido (hex, max 31 byte)";
    return PressStatus::Error;
  }
  TxParams t;
  t.from_json(body);
  TxParams def;
  def.duration = 400;
  def.interval = 20;
  def.repeats = 1;
  def.gap = 100;
  const cJSON *rid = cJSON_GetObjectItem(body, "remote_id");
  Remote *r = cJSON_IsNumber(rid) ? find(rid->valueint) : nullptr;
  if (r) t.merge_from(r->tx);
  t.merge_from(def);
  TxPlan plan;
  plan.interval_ms = t.interval;
  plan.repeats = t.repeats;
  plan.gap_ms = t.gap;
  TxFrame f;
  f.adv = data;
  f.duration_ms = t.duration;
  plan.frames.push_back(f);
  bool clone = cJSON_IsTrue(cJSON_GetObjectItem(body, "clone"));
  if (clone) {
    plan.addr_mode = TxAddrMode::Custom;
    const char *a = cJSON_GetStringValue(cJSON_GetObjectItem(body, "address"));
    const char *at = cJSON_GetStringValue(cJSON_GetObjectItem(body, "addr_type"));
    if (a) {
      if (!BdAddr::parse(a, plan.addr)) {
        err = "indirizzo non valido";
        return PressStatus::Error;
      }
      plan.addr_type = (at && strcmp(at, "public") == 0) ? AddrType::Public : AddrType::Random;
    } else if (r && r->has_addr) {
      plan.addr = r->addr;
      plan.addr_type = r->addr_type;
    } else {
      err = "indirizzo da clonare mancante";
      return PressStatus::Error;
    }
  }
  plan.label = "diagnostica";
  TxResult tr = radio_.transmit(plan, &err);
  if (tr == TxResult::Busy) {
    err = "trasmissione già in corso";
    return PressStatus::Busy;
  }
  ESP_LOGI(TAG, "diagnostica: invio %s (%s)", adv, clone ? plan.addr.str().c_str() : "indirizzo ESP");
  return tr == TxResult::Queued ? PressStatus::Ok : PressStatus::Error;
}

// ------------------------------------------------------------------ backup

std::string Hub::export_json() {
  Lock l(mtx_);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "format", "lamp-hub");
  cJSON_AddNumberToObject(o, "version", 1);
  cJSON *arr = cJSON_AddArrayToObject(o, "remotes");
  for (auto &r : remotes_) cJSON_AddItemToArray(arr, remote_to_json(r, false));
  char *s = cJSON_Print(o);  // formattato: è un file per l'utente
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(o);
  return out;
}

bool Hub::import_json(const cJSON *body, bool replace, std::string &err, int *count) {
  Lock l(mtx_);
  const cJSON *arr = cJSON_GetObjectItem(body, "remotes");
  if (!cJSON_IsArray(arr)) {
    err = "file non valido: manca \"remotes\"";
    return false;
  }
  std::vector<Remote> in;
  const cJSON *it;
  cJSON_ArrayForEach(it, arr) {
    Remote r;
    if (!remote_from_json(it, r, err)) return false;
    if (!driver(r.protocol)) {
      err = "protocollo non supportato: " + r.protocol;
      return false;
    }
    in.push_back(r);
  }
  if (replace) {
    for (auto &r : remotes_) store_.erase("r" + std::to_string(r.id));
    remotes_.clear();
    next_id_ = 1;
  }
  for (auto &r : in) {
    // nomi univoci: in caso di conflitto aggiunge " (2)", " (3)", ...
    std::string base = r.name;
    for (int n = 2; name_taken(proto::slugify(r.name), 0); ++n) r.name = base + " (" + std::to_string(n) + ")";
    r.slug = proto::slugify(r.name);
    r.id = next_id_++;
    for (auto &b : r.buttons) b.slug = proto::slugify(b.name);
    remotes_.push_back(r);
    save_remote(r);
  }
  save_meta();
  for (auto &e : detector_.entries()) e.saved_remote = 0;
  if (count) *count = (int) in.size();
  ESP_LOGI(TAG, "importati %u telecomandi (%s)", (unsigned) in.size(), replace ? "sostituzione" : "aggiunta");
  return true;
}

void Hub::factory_reset() {
  Lock l(mtx_);
  for (auto &r : remotes_) store_.erase("r" + std::to_string(r.id));
  remotes_.clear();
  next_id_ = 1;
  save_meta();
  store_.erase("last");
  ESP_LOGW(TAG, "configurazione telecomandi cancellata");
}

}  // namespace hub
