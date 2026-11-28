#include "sysinfo.h"
#include <arpa/inet.h>
#include <cstdio>
#include <cstring>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <unistd.h>
#include "file_store.h"

namespace lh {

std::string iface_ip(const std::string &iface) {
  ifaddrs *list = nullptr;
  if (getifaddrs(&list) != 0) return "";
  std::string match, any;
  for (ifaddrs *i = list; i; i = i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
    char buf[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &((sockaddr_in *) i->ifa_addr)->sin_addr, buf, sizeof(buf));
    if (iface == i->ifa_name) match = buf;
    else if (any.empty() && strcmp(i->ifa_name, "lo") != 0) any = buf;
  }
  freeifaddrs(list);
  return match.empty() ? any : match;
}

bool iface_mac(const std::string &iface, uint8_t mac[6]) {
  std::string s;
  if (!read_file("/sys/class/net/" + iface + "/address", s)) return false;
  unsigned v[6];
  if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; ++i) mac[i] = (uint8_t) v[i];
  return true;
}

static std::string run(const std::string &cmd) {
  std::string out;
  FILE *p = popen(cmd.c_str(), "r");
  if (!p) return out;
  char buf[128];
  while (fgets(buf, sizeof(buf), p)) out += buf;
  pclose(p);
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  return out;
}

std::string wifi_ssid(const std::string &iface) {
  std::string s = run("iwgetid -r " + iface + " 2>/dev/null");
  if (s.empty()) s = run("nmcli -t -f active,ssid dev wifi 2>/dev/null | grep '^yes:' | cut -d: -f2");
  return s;
}

int wifi_rssi(const std::string &iface) {
  std::string s;
  if (!read_file("/proc/net/wireless", s)) return 0;
  size_t p = s.find(iface + ":");
  if (p == std::string::npos) return 0;
  int status;
  float link, level;
  if (sscanf(s.c_str() + p + iface.size() + 1, "%x %f %f", &status, &link, &level) == 3) return (int) level;
  return 0;
}

uint64_t mem_available() {
  std::string s;
  if (!read_file("/proc/meminfo", s)) return 0;
  size_t p = s.find("MemAvailable:");
  return p == std::string::npos ? 0 : strtoull(s.c_str() + p + 13, nullptr, 10) * 1024;
}

std::string host_name() {
  char h[64] = {0};
  gethostname(h, sizeof(h) - 1);
  return h;
}

}  // namespace lh
