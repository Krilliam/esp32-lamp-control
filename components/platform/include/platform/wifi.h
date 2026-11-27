#pragma once
// Wi-Fi: STA con credenziali in NVS; al primo avvio (o se la connessione fallisce)
// apre l'AP "Lampade-Setup-XXXX" con captive portal (DNS che risponde a tutto).
#include <string>

namespace platform {

struct WifiStatus {
  bool sta_connected = false;
  bool ap_active = false;
  std::string ssid;
  std::string ip;
  std::string ap_ssid;
  int rssi = 0;
};

void wifi_start(const char *hostname);
WifiStatus wifi_status();
bool wifi_set_credentials(const std::string &ssid, const std::string &pass);
std::string wifi_scan_json();  // {"networks":[{"ssid":..,"rssi":..,"secure":..}]}
const char *wifi_hostname();

}  // namespace platform
