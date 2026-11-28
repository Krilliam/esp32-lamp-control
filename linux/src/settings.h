#pragma once
// Impostazioni del servizio: <data>/settings.json (modificabili dalla pagina web)
#include <cstdint>
#include <string>

namespace lh {

struct Settings {
  std::string token;
  std::string bt_mac;          // MAC pubblico forzato (vuoto = di fabbrica)
  uint16_t scan_interval = 50;
  uint16_t scan_window = 30;
};

struct Options {               // da riga di comando
  std::string data_dir = "/var/lib/lamp-hub";
  std::string www_dir = "/opt/lamp-hub/www";
  int hci = 0;
  int port = 80;               // 80 è obbligatoria per Alexa (Echo Dot 3a gen)
  std::string iface = "wlan0"; // interfaccia di rete (IP per Alexa/SSDP, MAC del bridge Hue)
  bool debug = false;
};

Settings &settings();
bool settings_load(const std::string &data_dir);
bool settings_save();

}  // namespace lh
