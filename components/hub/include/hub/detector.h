#pragma once
// Elenco dei telecomandi "rilevati" via scansione BLE (indipendente dall'hardware).
#include <cstdint>
#include <string>
#include <vector>
#include "hub/radio.h"

struct cJSON;

namespace hub {

struct Detected {
  std::string key;            // es. "raw:73:70:65:65:64:6D" oppure "fanlamp:fanlamp_pro_v3:1A2B3C4D:0"
  std::string protocol;       // "raw" | "fanlamp"
  std::string summary;        // descrizione del pacchetto decodificato (fanlamp)
  BdAddr addr;
  AddrType addr_type = AddrType::Public;
  uint8_t evt_type = 0;
  int8_t rssi = 0;
  uint8_t len = 0;
  uint8_t data[31] = {0};
  bool has_mfr = false;
  uint16_t company = 0;
  uint32_t packets = 0;
  uint32_t presses = 0;        // raffiche distinte (pausa > PRESS_GAP_MS)
  uint8_t burst_distinct = 0;  // payload diversi nell'ultima raffica
  uint32_t burst_packets = 0;
  int64_t first_ms = 0, last_ms = 0, burst_start_ms = 0;
  int saved_remote = 0;        // id del telecomando salvato corrispondente (0 = nuovo)
  uint32_t last_hash = 0;      // hash dell'ultimo payload
  uint32_t burst_hashes[4] = {0};
};

class Detector {
 public:
  static constexpr int64_t PRESS_GAP_MS = 250;
  static constexpr size_t MAX_ENTRIES = 40;

  // Aggiorna/crea la voce. Ritorna la voce e se è iniziata una nuova raffica (nuova pressione).
  Detected *update(const std::string &key, const std::string &protocol, const AdvPacket &p, bool *new_press);
  void clear() { entries_.clear(); }
  void to_json(cJSON *arr, int64_t now_ms, bool all) const;
  std::vector<Detected> &entries() { return entries_; }

 private:
  std::vector<Detected> entries_;
};

uint32_t hash_bytes(const uint8_t *d, size_t n);

}  // namespace hub
