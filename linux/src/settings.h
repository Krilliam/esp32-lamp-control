#pragma once
// Impostazioni del servizio: <data>/settings.json (modificabili dalla pagina web)
#include <cstdint>
#include <string>

namespace lh {

struct Settings {
  std::string token;
  std::string bt_mac;          // MAC pubblico forzato (vuoto = di fabbrica)
  // Pi Zero 2 W / Banana Pi: Wi-Fi e Bluetooth condividono chip e antenna. Ascolto al 15% del tempo
  // (30 ms ogni 200) lascia l'85% al Wi-Fi; i telecomandi trasmettono per centinaia di ms e si sentono lo stesso.
  uint16_t scan_interval = 200;
  uint16_t scan_window = 30;
  // Modalità leggera: il controller scarta i pacchetti ripetuti (filtro duplicati), azzerato ogni
  // scan_lite_reset_ms così una nuova pressione dello stesso tasto passa comunque.
  bool scan_lite = true;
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
