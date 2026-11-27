#pragma once
// Parsing delle strutture AD (Advertising Data) di un pacchetto BLE legacy (max 31 byte).
#include <cstdint>
#include <cstddef>
#include "protocols/hexutil.h"

namespace proto {

static constexpr uint8_t AD_FLAGS = 0x01;
static constexpr uint8_t AD_UUID16_INCOMPLETE = 0x02;
static constexpr uint8_t AD_UUID16_COMPLETE = 0x03;
static constexpr uint8_t AD_NAME_SHORT = 0x08;
static constexpr uint8_t AD_NAME_COMPLETE = 0x09;
static constexpr uint8_t AD_SERVICE_DATA16 = 0x16;
static constexpr uint8_t AD_MANUFACTURER = 0xFF;

struct AdField {
  uint8_t type = 0;
  const uint8_t *data = nullptr;  // puntatore dentro il buffer originale
  uint8_t len = 0;                // lunghezza del solo contenuto (senza byte len/type)
  uint8_t offset = 0;             // offset del contenuto nel buffer originale
};

// Itera i campi AD. Ritorna il numero di campi trovati (max `max_fields`).
size_t parse_ad(const uint8_t *buf, size_t len, AdField *fields, size_t max_fields);

struct AdSummary {
  bool has_flags = false;
  uint8_t flags = 0;
  bool has_mfr = false;
  uint16_t company = 0;          // primi 2 byte del manufacturer data (little endian)
  const uint8_t *mfr_payload = nullptr;  // dopo il company id
  uint8_t mfr_payload_len = 0;
  uint8_t mfr_offset = 0;        // offset del payload (dopo company id) nel buffer
  char name[32] = {0};
  // Primo campo "dati" (03/05/07/16/FF) come in ha-ble-adv (BleAdvAdvertisement.FromRaw)
  uint8_t main_type = 0;
  const uint8_t *main_data = nullptr;
  uint8_t main_len = 0;
};

AdSummary summarize_ad(const uint8_t *buf, size_t len);

}  // namespace proto
