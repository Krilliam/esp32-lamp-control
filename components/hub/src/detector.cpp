#include "hub/detector.h"
#include <algorithm>
#include "cJSON.h"
#include "protocols/adv.h"
#include "protocols/hexutil.h"

namespace hub {

uint32_t hash_bytes(const uint8_t *d, size_t n) {
  uint32_t h = 2166136261u;  // FNV-1a
  for (size_t i = 0; i < n; ++i) h = (h ^ d[i]) * 16777619u;
  return h;
}

Detected *Detector::update(const std::string &key, const std::string &protocol, const AdvPacket &p, bool *new_press) {
  Detected *e = nullptr;
  for (auto &x : entries_)
    if (x.key == key) {
      e = &x;
      break;
    }
  if (!e) {
    if (entries_.size() >= MAX_ENTRIES) {
      // Scarta la voce vista meno di recente (preferendo quelle non salvate)
      auto victim = std::min_element(entries_.begin(), entries_.end(), [](const Detected &a, const Detected &b) {
        if ((a.saved_remote != 0) != (b.saved_remote != 0)) return a.saved_remote == 0;
        return a.last_ms < b.last_ms;
      });
      entries_.erase(victim);
    }
    entries_.emplace_back();
    e = &entries_.back();
    e->key = key;
    e->first_ms = p.t_ms;
    e->last_ms = p.t_ms - PRESS_GAP_MS - 1;
  }
  e->protocol = protocol;
  uint32_t h = hash_bytes(p.data, p.len);
  bool np = (p.t_ms - e->last_ms) > PRESS_GAP_MS;
  if (np) {
    e->presses++;
    e->burst_start_ms = p.t_ms;
    e->burst_distinct = 0;
    e->burst_packets = 0;
    memset(e->burst_hashes, 0, sizeof(e->burst_hashes));
  }
  bool seen = false;
  for (uint32_t bh : e->burst_hashes)
    if (bh == h) seen = true;
  if (!seen) {
    if (e->burst_distinct < 4) e->burst_hashes[e->burst_distinct] = h;
    if (e->burst_distinct < 255) e->burst_distinct++;
  }
  e->burst_packets++;
  e->packets++;
  e->addr = p.addr;
  e->addr_type = p.addr_type;
  e->evt_type = p.evt_type;
  e->rssi = p.rssi;
  e->len = p.len;
  memcpy(e->data, p.data, p.len);
  e->last_ms = p.t_ms;
  e->last_hash = h;
  auto s = proto::summarize_ad(p.data, p.len);
  e->has_mfr = s.has_mfr;
  e->company = s.company;
  if (new_press) *new_press = np;
  return e;
}

static const char *evt_name(uint8_t t) {
  switch (t) {
    case ADV_IND: return "ADV_IND";
    case ADV_DIRECT_IND: return "ADV_DIRECT_IND";
    case ADV_SCAN_IND: return "ADV_SCAN_IND";
    case ADV_NONCONN_IND: return "ADV_NONCONN_IND";
    case SCAN_RSP: return "SCAN_RSP";
    default: return "?";
  }
}

void Detector::to_json(cJSON *arr, int64_t now_ms, bool all) const {
  std::vector<const Detected *> v;
  for (auto &e : entries_) v.push_back(&e);
  std::sort(v.begin(), v.end(), [](const Detected *a, const Detected *b) { return a->last_ms > b->last_ms; });
  for (auto *e : v) {
    // "probabile telecomando": protocollo riconosciuto, oppure non connettibile con manufacturer data
    bool likely = e->protocol != "raw" || (e->evt_type == ADV_NONCONN_IND && e->has_mfr);
    if (!all && !likely && !e->saved_remote) continue;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "key", e->key.c_str());
    cJSON_AddStringToObject(o, "protocol", e->protocol.c_str());
    cJSON_AddStringToObject(o, "address", e->addr.str().c_str());
    cJSON_AddStringToObject(o, "addr_type", e->addr_type == AddrType::Public ? "public" : "random");
    if (e->addr_type == AddrType::Random) cJSON_AddStringToObject(o, "addr_kind", e->addr.random_kind());
    cJSON_AddStringToObject(o, "pdu", evt_name(e->evt_type));
    cJSON_AddNumberToObject(o, "rssi", e->rssi);
    cJSON_AddStringToObject(o, "adv", proto::to_hex(e->data, e->len).c_str());
    auto s = proto::summarize_ad(e->data, e->len);
    if (s.has_flags) cJSON_AddNumberToObject(o, "flags", s.flags);
    if (s.has_mfr) {
      char c[8];
      snprintf(c, sizeof(c), "%04X", s.company);
      cJSON_AddStringToObject(o, "company", c);
      cJSON_AddStringToObject(o, "payload", proto::to_hex(s.mfr_payload, s.mfr_payload_len).c_str());
    }
    if (s.name[0]) cJSON_AddStringToObject(o, "name", s.name);
    if (!e->summary.empty()) cJSON_AddStringToObject(o, "decoded", e->summary.c_str());
    cJSON_AddNumberToObject(o, "packets", e->packets);
    cJSON_AddNumberToObject(o, "presses", e->presses);
    cJSON_AddNumberToObject(o, "burst_packets", e->burst_packets);
    cJSON_AddNumberToObject(o, "burst_distinct", e->burst_distinct);
    cJSON_AddNumberToObject(o, "age_ms", (double) (now_ms - e->last_ms));
    cJSON_AddBoolToObject(o, "likely", likely);
    cJSON_AddNumberToObject(o, "saved_remote", e->saved_remote);
    cJSON_AddItemToArray(arr, o);
  }
}

}  // namespace hub
