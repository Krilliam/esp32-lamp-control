#pragma once
// Codec "FanLamp Pro" / "LampSmart Pro" (v1, v2, v3 e varianti dei telecomandi fisici).
//
// PORTING FEDELE (nessuna parte inventata) da:
//   NicoIIT/ha-ble-adv  custom_components/ble_adv/codecs/fanlamp.py   (classi FanLampEncoderV1Base,
//                       V1R0, V1R1, V1, V1aa, V2; elenchi FLCODECS / LSCODECS; tabelle di traduzione)
//                       custom_components/ble_adv/codecs/utils.py     (whiten, reverse_all)
//                       custom_components/ble_adv/codecs/models.py    (BleAdvCodec.decode_adv / encode_advs)
//                       custom_components/ble_adv/codecs/__init__.py  (DYN_CODEC_PARAM_MAP: v2/v3/varianti)
//   NicoIIT/esphome-components  components/ble_adv_handler/fanlamp_pro.cpp / .h (versione C++ di
//                       riferimento: stessa firma AES e tabella XBOXES), codec.py (varianti v1/v2/v3)
// Vettori di test: ha-ble-adv tests/codecs/test_fanlamp.py (riportati in test/host/test_fanlamp.cpp).
//
// Contiene anche il codec "remote_v4" (telecomandi fisici generici, es. GM-2.4G con indirizzo 73:70:65:65:64:6D),
// porting di ha-ble-adv custom_components/ble_adv/codecs/remotes.py (RemoteEncoder) e tests/codecs/test_remotes.py.
//
// "v3" = codec fanlamp_pro_v2 con firma AES (parametri dinamici [True, [0x20,0x80,0x00]]).
#include <cstddef>
#include <cstdint>
#include <string>
#include "protocols/hexutil.h"

namespace proto {
namespace fanlamp {

enum class Kind : uint8_t { V1, V1aa, V1R0, V1R1, V2, RemoteV4 };

struct Codec {
  const char *id;          // codec_id di ha-ble-adv (es. "fanlamp_pro_v1", "remote_v1", "fanlamp_pro_v2/r")
  Kind kind;
  uint8_t ble_type;        // tipo AD che contiene il payload (0x03, 0x16, 0xFF)
  int ad_flag;             // flags AD da aggiungere in trasmissione (-1 = nessuna)
  uint8_t hdr[5];          // header in chiaro
  uint8_t hdr_len;
  uint8_t arg2;            // V1: valore di arg2 (0x83 fanlamp, 0x81 lampsmart, 0x00)
  bool arg2_only_on_pair;  // V1
  bool xor1;               // V1
  int forced_crc2;         // V1: CRC2 fisso (-1 = calcolato)
  uint16_t device_type;    // V2: 0x0400 fanlamp, 0x0100 lampsmart
  bool encodable;          // false = solo ricezione in ha-ble-adv (telecomandi r0/r1)
};

// Variante "visibile": nome usato da ha-ble-adv/ESPHome (es. "fanlamp_pro_v3") -> codec + parametri V2
struct Variant {
  const char *name;
  const char *codec_id;
  bool v2_sign;        // solo V2
  uint8_t v2_pfx[3];   // solo V2: primi 3 byte decodificati
  const char *label;   // descrizione per la pagina web
};

struct Cmd {
  uint8_t cmd = 0, param = 0;
  uint8_t args[4] = {0, 0, 0, 0};  // arg0..arg3 (arg3 usato solo dai telecomandi r0/r1)
};

struct Config {
  uint32_t id = 0;
  uint8_t index = 0;
  uint8_t tx_count = 0;
  uint16_t seed = 0;
  bool v2_sign = false;
  uint8_t v2_pfx[3] = {0, 0, 0};
};

const Codec *codecs(size_t *count);
const Codec *find_codec(const std::string &id);
const Variant *variants(size_t *count);
const Variant *find_variant(const std::string &name);
// Nome della variante per un pacchetto decodificato (es. "fanlamp_pro_v3"), o codec_id[/params]
std::string variant_name(const Codec &c, const Config &cfg);
// Massimo valore di seed (0 = il codec non usa seed)
uint16_t seed_max(const Codec &c);

// Decodifica il contenuto di UN campo AD (tipo `ble_type`, senza byte len/type).
bool decode(const Codec &c, uint8_t ble_type, const uint8_t *raw, size_t len, Cmd &cmd, Config &cfg);
// Decodifica un advertising completo (strutture AD) provando tutti i codec.
const Codec *decode_adv(const uint8_t *adv, size_t len, Cmd &cmd, Config &cfg);
// Codifica: restituisce il contenuto del campo AD (senza len/type)...
bool encode_raw(const Codec &c, const Cmd &cmd, const Config &cfg, Bytes &raw);
// ...oppure l'advertising completo (flags + campo AD), pronto da trasmettere.
bool encode_adv(const Codec &c, const Cmd &cmd, const Config &cfg, Bytes &adv);

// Nome leggibile di un comando (dalle tabelle di traduzione di fanlamp.py / remotes.py)
const char *cmd_name(uint8_t cmd);
const char *cmd_name(const Codec &c, uint8_t cmd);
std::string describe(const Codec &c, const Cmd &cmd, const Config &cfg);
std::string describe(const Cmd &cmd, const Config &cfg);

// Funzioni di base (esposte per i test)
void whiten(uint8_t *buf, size_t len, uint8_t seed, uint8_t xorer = 0);
uint8_t reverse8(uint8_t x);
uint16_t crc16_ccitt(const uint8_t *buf, size_t len, uint16_t init);  // = binascii.crc_hqx

}  // namespace fanlamp
}  // namespace proto
