#include "hub/model.h"
#include "cJSON.h"
#include "protocols/text.h"

namespace hub {

void TxParams::merge_from(const TxParams &f) {
  if (!duration) duration = f.duration;
  if (!interval) interval = f.interval;
  if (!repeats) repeats = f.repeats;
  if (!gap) gap = f.gap;
  if (strategy.empty()) strategy = f.strategy;
  if (inc_index < 0) inc_index = f.inc_index;
}

void TxParams::to_json(cJSON *o) const {
  if (duration) cJSON_AddNumberToObject(o, "duration", duration);
  if (interval) cJSON_AddNumberToObject(o, "interval", interval);
  if (repeats) cJSON_AddNumberToObject(o, "repeats", repeats);
  if (gap) cJSON_AddNumberToObject(o, "gap", gap);
  if (!strategy.empty()) cJSON_AddStringToObject(o, "strategy", strategy.c_str());
  if (inc_index >= 0) cJSON_AddNumberToObject(o, "inc_index", inc_index);
}

static int num(const cJSON *o, const char *k, int def) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsNumber(v) ? v->valueint : def;
}
static std::string str(const cJSON *o, const char *k, const char *def = "") {
  const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, k));
  return s ? s : def;
}

void TxParams::from_json(const cJSON *o) {
  if (!o) return;
  auto clamp = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };
  duration = (uint16_t) clamp(num(o, "duration", 0), 0, 10000);
  interval = (uint16_t) clamp(num(o, "interval", 0), 0, 1000);
  if (interval && interval < 20) interval = 20;
  repeats = (uint8_t) clamp(num(o, "repeats", 0), 0, 20);
  gap = (uint16_t) clamp(num(o, "gap", 0), 0, 5000);
  strategy = str(o, "strategy");
  inc_index = clamp(num(o, "inc_index", -1), -1, 30);
}

Button *Remote::find_button(int bid) {
  for (auto &b : buttons)
    if (b.id == bid) return &b;
  return nullptr;
}

int Remote::next_button_id() const {
  int m = 0;
  for (auto &b : buttons)
    if (b.id > m) m = b.id;
  return m + 1;
}

cJSON *button_to_json(const Remote &r, const Button &b) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "id", b.id);
  cJSON_AddStringToObject(o, "name", b.name.c_str());
  cJSON_AddStringToObject(o, "slug", b.slug.c_str());
  cJSON *d = cJSON_AddObjectToObject(o, "data");
  if (!b.frames.empty()) {
    cJSON_AddStringToObject(d, "adv", proto::to_hex(b.frames[0]).c_str());
    if (b.frames.size() > 1) {
      cJSON *fr = cJSON_AddArrayToObject(d, "frames");
      for (auto &f : b.frames) cJSON_AddItemToArray(fr, cJSON_CreateString(proto::to_hex(f).c_str()));
    }
  }
  if (b.has_cmd) {
    cJSON_AddNumberToObject(d, "cmd", b.cmd.cmd);
    cJSON_AddNumberToObject(d, "param", b.cmd.param);
    int a[4] = {b.cmd.args[0], b.cmd.args[1], b.cmd.args[2], b.cmd.args[3]};
    cJSON_AddItemToObject(d, "args", cJSON_CreateIntArray(a, 4));
  }
  cJSON *tx = cJSON_AddObjectToObject(o, "tx");
  b.tx.to_json(tx);
  return o;
}

cJSON *remote_to_json(const Remote &r, bool runtime) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "id", r.id);
  cJSON_AddStringToObject(o, "name", r.name.c_str());
  cJSON_AddStringToObject(o, "slug", r.slug.c_str());
  cJSON_AddStringToObject(o, "protocol", r.protocol.c_str());
  if (r.has_addr) {
    cJSON_AddStringToObject(o, "address", r.addr.str().c_str());
    cJSON_AddStringToObject(o, "addr_type", r.addr_type == AddrType::Public ? "public" : "random");
  }
  cJSON_AddBoolToObject(o, "clone_addr", r.clone_addr);
  cJSON *p = cJSON_AddObjectToObject(o, "params");
  if (r.protocol == "raw" && r.has_company) {
    char c[8];
    snprintf(c, sizeof(c), "%04X", r.company);
    cJSON_AddStringToObject(p, "company", c);
  }
  if (r.protocol == "raw" && !r.raw_id.empty()) cJSON_AddStringToObject(p, "id_prefix", r.raw_id.c_str());
  if (r.protocol == "fanlamp") {
    char id[12];
    snprintf(id, sizeof(id), "0x%08lX", (unsigned long) r.fl_id);
    cJSON_AddStringToObject(p, "codec", r.codec.c_str());
    cJSON_AddStringToObject(p, "id", id);
    cJSON_AddNumberToObject(p, "index", r.fl_index);
    cJSON_AddBoolToObject(p, "virtual", r.fl_virtual);
  }
  cJSON *tx = cJSON_AddObjectToObject(o, "tx");
  r.tx.to_json(tx);
  cJSON *bs = cJSON_AddArrayToObject(o, "buttons");
  for (auto &b : r.buttons) cJSON_AddItemToArray(bs, button_to_json(r, b));
  if (runtime && r.last.button_id) {
    cJSON *l = cJSON_AddObjectToObject(o, "last");
    cJSON_AddNumberToObject(l, "button_id", r.last.button_id);
    cJSON_AddStringToObject(l, "button", r.last.button.c_str());
    cJSON_AddStringToObject(l, "source", r.last.source.c_str());
    cJSON_AddNumberToObject(l, "uptime_ms", (double) r.last.uptime_ms);
    if (r.last.epoch) cJSON_AddNumberToObject(l, "epoch", (double) r.last.epoch);
  }
  return o;
}

static bool button_from_json(const cJSON *o, Button &b, std::string &err) {
  b.id = num(o, "id", 0);
  b.name = str(o, "name");
  if (b.name.empty()) {
    err = "pulsante senza nome";
    return false;
  }
  b.slug = proto::slugify(b.name);
  const cJSON *d = cJSON_GetObjectItemCaseSensitive(o, "data");
  b.frames.clear();
  if (d) {
    const cJSON *fr = cJSON_GetObjectItemCaseSensitive(d, "frames");
    if (cJSON_IsArray(fr)) {
      const cJSON *it;
      cJSON_ArrayForEach(it, fr) {
        proto::Bytes x;
        if (cJSON_IsString(it) && proto::from_hex(it->valuestring, x) && !x.empty() && x.size() <= 31)
          b.frames.push_back(x);
      }
    }
    if (b.frames.empty()) {
      proto::Bytes x;
      std::string adv = str(d, "adv");
      if (!adv.empty()) {
        if (!proto::from_hex(adv, x) || x.size() > 31) {
          err = "adv non valido nel pulsante " + b.name;
          return false;
        }
        b.frames.push_back(x);
      }
    }
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(d, "cmd");
    if (cJSON_IsNumber(c)) {
      b.has_cmd = true;
      b.cmd.cmd = (uint8_t) c->valueint;
      b.cmd.param = (uint8_t) num(d, "param", 0);
      const cJSON *a = cJSON_GetObjectItemCaseSensitive(d, "args");
      for (int i = 0; i < 4; ++i) {
        const cJSON *ai = cJSON_IsArray(a) ? cJSON_GetArrayItem(a, i) : nullptr;
        b.cmd.args[i] = cJSON_IsNumber(ai) ? (uint8_t) ai->valueint : 0;
      }
    }
  }
  b.tx = TxParams();
  b.tx.from_json(cJSON_GetObjectItemCaseSensitive(o, "tx"));
  return true;
}

bool remote_from_json(const cJSON *o, Remote &r, std::string &err) {
  if (!cJSON_IsObject(o)) {
    err = "telecomando non valido";
    return false;
  }
  r = Remote();
  r.id = num(o, "id", 0);
  r.name = str(o, "name");
  if (r.name.empty()) {
    err = "telecomando senza nome";
    return false;
  }
  r.slug = proto::slugify(r.name);
  r.protocol = str(o, "protocol", "raw");
  if (r.protocol != "raw" && r.protocol != "fanlamp") {
    err = "protocollo sconosciuto: " + r.protocol;
    return false;
  }
  std::string a = str(o, "address");
  if (!a.empty()) {
    if (!BdAddr::parse(a, r.addr)) {
      err = "indirizzo non valido: " + a;
      return false;
    }
    r.has_addr = true;
  }
  r.addr_type = str(o, "addr_type", "random") == "public" ? AddrType::Public : AddrType::Random;
  const cJSON *ca = cJSON_GetObjectItemCaseSensitive(o, "clone_addr");
  r.clone_addr = ca ? cJSON_IsTrue(ca) : true;
  const cJSON *p = cJSON_GetObjectItemCaseSensitive(o, "params");
  if (p) {
    std::string c = str(p, "company");
    if (!c.empty()) {
      r.has_company = true;
      r.company = (uint16_t) strtoul(c.c_str(), nullptr, 16);
    }
    r.raw_id = str(p, "id_prefix");
    r.codec = str(p, "codec");
    r.fl_id = (uint32_t) strtoul(str(p, "id", "0").c_str(), nullptr, 0);
    r.fl_index = (uint8_t) num(p, "index", 0);
    r.fl_virtual = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(p, "virtual"));
  }
  if (r.protocol == "fanlamp" && r.codec.empty()) {
    err = "telecomando fanlamp senza codec";
    return false;
  }
  r.tx.from_json(cJSON_GetObjectItemCaseSensitive(o, "tx"));
  const cJSON *bs = cJSON_GetObjectItemCaseSensitive(o, "buttons");
  const cJSON *it;
  cJSON_ArrayForEach(it, bs) {
    Button b;
    if (!button_from_json(it, b, err)) return false;
    if (!b.id) b.id = r.next_button_id();
    r.buttons.push_back(b);
  }
  return true;
}

}  // namespace hub
