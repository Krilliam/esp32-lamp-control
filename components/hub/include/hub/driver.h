#pragma once
// Interfaccia comune dei driver di protocollo. L'hub non sa nulla dei dettagli
// del protocollo: chiede al driver di riconoscere i pacchetti, apprendere i pulsanti
// e costruire il piano di trasmissione.
#include <string>
#include <vector>
#include "hub/model.h"
#include "hub/radio.h"

struct cJSON;

namespace hub {

// Risultato del riconoscimento di un pacchetto ricevuto
struct Recognition {
  std::string protocol;  // "raw" | "fanlamp"
  std::string key;       // chiave univoca del telecomando sorgente
  std::string summary;   // descrizione leggibile
  // raw: primi byte del manufacturer data = ID del telecomando (più telecomandi possono avere lo stesso indirizzo)
  std::string raw_id;
  // fanlamp
  std::string codec;
  uint32_t fl_id = 0;
  uint8_t fl_index = 0;
  uint8_t fl_tx_count = 0;
  uint16_t fl_seed = 0;
  FanCmd cmd;
};

// Raffica catturata in apprendimento
struct Capture {
  std::vector<AdvPacket> frames;  // payload distinti, nell'ordine di arrivo (max 4)
  Recognition first;              // riconoscimento del primo pacchetto
  uint32_t packets = 0;
  int64_t first_ms = 0, last_ms = 0;
};

class ProtocolDriver {
 public:
  virtual ~ProtocolDriver() = default;
  virtual const char *name() const = 0;
  // Riconosce un pacchetto (veloce: chiamato per ogni pacchetto ricevuto).
  virtual bool recognise(const AdvPacket &p, Recognition &out) = 0;
  // Il pacchetto riconosciuto proviene da questo telecomando salvato?
  virtual bool belongs(const Remote &r, const AdvPacket &p, const Recognition &rec) = 0;
  // Quale pulsante del telecomando corrisponde al pacchetto (0 = nessuno)
  virtual int identify_button(const Remote &r, const AdvPacket &p, const Recognition &rec) = 0;
  // Crea i parametri del telecomando a partire dal primo pacchetto rilevato
  virtual void init_remote(Remote &r, const AdvPacket &p, const Recognition &rec) = 0;
  // Riempie i dati del pulsante con la raffica catturata
  virtual bool learn(const Remote &r, const Capture &c, Button &b, std::string &err) = 0;
  // Costruisce la trasmissione per il pulsante
  virtual bool build(Remote &r, Button &b, TxPlan &plan, std::string &err) = 0;
  // Parametri di trasmissione predefiniti del protocollo
  virtual TxParams default_tx() const = 0;
};

}  // namespace hub
