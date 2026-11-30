#pragma once
// Modello dati: telecomandi e pulsanti (+ serializzazione JSON).
#include <cstdint>
#include <string>
#include <vector>
#include "hub/radio.h"
#include "protocols/hexutil.h"

struct cJSON;

namespace hub {

// Parametri di trasmissione. 0 / vuoto = eredita (pulsante -> telecomando -> default del driver)
struct TxParams {
  uint16_t duration = 0;  // ms di trasmissione per ripetizione
  uint16_t interval = 0;  // ms tra due advertising (min 20)
  uint8_t repeats = 0;    // ripetizioni della raffica
  uint16_t gap = 0;       // ms di pausa tra le ripetizioni
  std::string strategy;   // raw: "exact" (default) | "increment"
  int inc_index = -1;     // raw/increment: indice del byte (nell'advertising completo) da incrementare

  void merge_from(const TxParams &fallback);  // riempie i campi vuoti
  void to_json(cJSON *o) const;
  void from_json(const cJSON *o);
};

struct FanCmd {
  uint8_t cmd = 0, param = 0;
  uint8_t args[4] = {0, 0, 0, 0};
  bool operator==(const FanCmd &o) const {
    return cmd == o.cmd && param == o.param && memcmp(args, o.args, 4) == 0;
  }
};

struct LastPress {
  int button_id = 0;
  std::string button;   // nome
  std::string source;   // "physical" | "api" | "web" | ...
  int64_t uptime_ms = 0;
  int64_t epoch = 0;    // secondi Unix (0 se l'ora non è sincronizzata)
};

struct Button {
  int id = 0;
  std::string name, slug;
  // protocollo raw: frame catturati (advertising completi); frames[0] è il principale
  std::vector<proto::Bytes> frames;
  // protocollo fanlamp: comando
  bool has_cmd = false;
  FanCmd cmd;
  TxParams tx;
  uint32_t inc_counter = 0;  // runtime (strategia "increment")
};

struct Remote {
  int id = 0;
  std::string name, slug;
  std::string protocol;  // "raw" | "fanlamp"
  bool has_addr = false;
  BdAddr addr;
  AddrType addr_type = AddrType::Random;
  bool clone_addr = true;  // trasmetti con l'indirizzo del telecomando originale
  // raw
  bool has_company = false;
  uint16_t company = 0;
  std::string raw_id;      // ID del telecomando (hex, primi byte del payload); vuoto = solo indirizzo
  // fanlamp
  std::string codec;       // es. "fanlamp_pro_v3", "remote_v1"
  uint32_t fl_id = 0;
  uint8_t fl_index = 0;
  bool fl_virtual = false;  // true = telecomando creato dall'ESP32 e abbinato con "Abbina"
  uint8_t tx_count = 0;     // runtime
  int64_t last_rx_ms = 0;   // runtime: ultimo pacchetto ricevuto dal telecomando fisico
  int last_rx_button = 0;   // runtime
  TxParams tx;
  std::vector<Button> buttons;
  LastPress last;

  Button *find_button(int bid);
  int next_button_id() const;
};

// Serializzazione completa (per NVS / export). `runtime` aggiunge ultimo pulsante premuto ecc.
cJSON *remote_to_json(const Remote &r, bool runtime);
bool remote_from_json(const cJSON *o, Remote &r, std::string &err);
cJSON *button_to_json(const Remote &r, const Button &b);

}  // namespace hub
