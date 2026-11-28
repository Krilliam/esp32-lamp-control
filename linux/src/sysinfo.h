#pragma once
#include <cstdint>
#include <string>
namespace lh {
std::string iface_ip(const std::string &iface);       // IPv4 dell'interfaccia (o del primo IPv4 non locale)
bool iface_mac(const std::string &iface, uint8_t mac[6]);
std::string wifi_ssid(const std::string &iface);
int wifi_rssi(const std::string &iface);
uint64_t mem_available();
std::string host_name();
}  // namespace lh
