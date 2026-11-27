#pragma once
// Interfaccia tra la logica (hub) e la radio BLE. Nessuna dipendenza da NimBLE:
// il backend concreto è in components/ble_radio (ESP32/ESP32-S3), un domani potrebbe
// essere un altro stack (es. quello condiviso con Matter).
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace hub {

enum class AddrType : uint8_t { Public = 0, Random = 1 };

// Indirizzo BLE in ordine "di visualizzazione" (b[0] = byte più significativo: 73 in 73:70:65:65:64:6D)
struct BdAddr {
  uint8_t b[6] = {0};
  bool operator==(const BdAddr &o) const { return memcmp(b, o.b, 6) == 0; }
  bool operator!=(const BdAddr &o) const { return !(*this == o); }
  bool is_zero() const {
    for (uint8_t x : b)
      if (x) return false;
    return true;
  }
  std::string str() const;
  static bool parse(const std::string &s, BdAddr &out);
  // Tipo di indirizzo random secondo i 2 bit alti (solo informativo)
  const char *random_kind() const;
};

// Tipi PDU di advertising come riportati dall'HCI (LE Advertising Report)
enum AdvEvtType : uint8_t { ADV_IND = 0, ADV_DIRECT_IND = 1, ADV_SCAN_IND = 2, ADV_NONCONN_IND = 3, SCAN_RSP = 4 };

struct AdvPacket {
  BdAddr addr;
  AddrType addr_type = AddrType::Public;
  uint8_t evt_type = 0;
  int8_t rssi = 0;
  uint8_t len = 0;
  uint8_t data[31] = {0};
  int64_t t_ms = 0;  // timestamp di ricezione (ms dall'avvio)
};

struct TxFrame {
  std::vector<uint8_t> adv;  // AD structures complete (max 31 byte)
  uint16_t duration_ms = 0;  // per quanto tempo trasmettere questo frame
};

enum class TxAddrMode : uint8_t {
  Own = 0,     // indirizzo random statico dell'ESP32
  Custom = 1,  // `addr` / `addr_type` (clonazione del telecomando originale)
};

struct TxPlan {
  TxAddrMode addr_mode = TxAddrMode::Own;
  BdAddr addr;
  AddrType addr_type = AddrType::Random;
  std::vector<TxFrame> frames;
  uint16_t interval_ms = 20;  // intervallo di advertising (min 20 ms per il controller BLE 4.2)
  uint8_t repeats = 1;        // quante volte ripetere la sequenza dei frame
  uint16_t gap_ms = 0;        // pausa tra le ripetizioni
  std::string label;          // per i log
};

enum class TxResult { Queued, Busy, Error };

class IRadio {
 public:
  virtual ~IRadio() = default;
  // Accoda la trasmissione (non bloccante). Busy se c'è già una trasmissione in corso.
  virtual TxResult transmit(const TxPlan &plan, std::string *err) = 0;
  virtual bool busy() const = 0;
  // Indirizzo pubblico attuale del controller BLE (in ordine di visualizzazione)
  virtual BdAddr public_addr() const = 0;
  virtual bool ready() const = 0;
};

}  // namespace hub
