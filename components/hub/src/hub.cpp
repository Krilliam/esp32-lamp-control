#include "hub/hub.h"
#include "cJSON.h"
#include "protocols/adv.h"

namespace hub {

using Lock = std::lock_guard<std::recursive_mutex>;

void Hub::process_adv(const AdvPacket &p) {
  Lock l(mtx_);
  adv_count_++;
  // Fase 1: tutto ciò che non è connettibile va nell'elenco come "raw" (chiave = indirizzo).
  if (p.len == 0) return;
  if (p.evt_type == ADV_IND || p.evt_type == ADV_DIRECT_IND || p.evt_type == SCAN_RSP) return;
  std::string key = "raw:" + p.addr.str();
  detector_.update(key, "raw", p, nullptr);
}

void Hub::tick() {}

std::string Hub::detected_json(bool all) {
  Lock l(mtx_);
  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "detected");
  detector_.to_json(arr, clock_(), all);
  cJSON_AddNumberToObject(root, "adv_count", adv_count_);
  char *s = cJSON_PrintUnformatted(root);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(root);
  return out;
}

void Hub::clear_detected() {
  Lock l(mtx_);
  detector_.clear();
}

}  // namespace hub
