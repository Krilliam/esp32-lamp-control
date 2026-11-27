#pragma once
// Impostazioni generali (NVS, namespace "cfg").
#include <cstdint>
#include <string>

namespace platform {

struct Settings {
  std::string token;            // token API (vuoto = nessuna protezione)
  std::string bt_mac;           // MAC Bluetooth pubblico forzato (vuoto = quello di fabbrica)
  uint16_t scan_interval = 50;  // ms
  uint16_t scan_window = 30;    // ms
};

Settings &settings();
bool settings_load();
bool settings_save();
// Da chiamare PRIMA di inizializzare il Bluetooth: applica bt_mac (se impostato).
void settings_apply_bt_mac();

}  // namespace platform
