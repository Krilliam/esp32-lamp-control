// Adattatore Linux del bridge Hue emulato: coda dei comandi con std::thread e risponditore SSDP.
#include "alexa_linux.h"

#include <arpa/inet.h>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <netinet/in.h>
#include <random>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include "alexa/hue_core.h"
#include "esp_log.h"
#include "sysinfo.h"

static const char *TAG = "alexa";

namespace lh {

static std::mutex s_mtx;
static std::condition_variable s_cv;
static std::deque<alexa::Action> s_queue;

static void worker() {
  for (;;) {
    alexa::Action a;
    {
      std::unique_lock<std::mutex> l(s_mtx);
      s_cv.wait(l, [] { return !s_queue.empty(); });
      a = s_queue.front();
      s_queue.pop_front();
    }
    alexa::core().run_action(a);
  }
}

static void ssdp(std::string iface) {
  std::mt19937 rng(std::random_device{}());
  for (;;) {
    std::string ip = iface_ip(iface);
    if (ip.empty()) {
      std::this_thread::sleep_for(std::chrono::seconds(2));
      continue;
    }
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int one = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(1900);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    ip_mreq mreq = {};
    mreq.imr_multiaddr.s_addr = inet_addr("239.255.255.250");
    mreq.imr_interface.s_addr = inet_addr(ip.c_str());
    if (bind(sock, (sockaddr *) &addr, sizeof(addr)) < 0 ||
        setsockopt(sock, IPPROTO_IP, IP_ADD_MEMBERSHIP, &mreq, sizeof(mreq)) < 0) {
      ESP_LOGE(TAG, "SSDP: impossibile ascoltare su UDP 1900 (%s)", strerror(errno));
      close(sock);
      std::this_thread::sleep_for(std::chrono::seconds(10));
      continue;
    }
    timeval tv = {5, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ESP_LOGI(TAG, "SSDP in ascolto (bridge Hue emulato su http://%s/description.xml)", ip.c_str());
    char buf[700];
    while (iface_ip(iface) == ip) {
      sockaddr_in from;
      socklen_t fl = sizeof(from);
      ssize_t n = recvfrom(sock, buf, sizeof(buf) - 1, 0, (sockaddr *) &from, &fl);
      if (n <= 0 || !alexa::core().enabled()) continue;
      buf[n] = 0;
      if (!alexa::HueCore::is_hue_msearch(buf)) continue;
      std::string resp = alexa::core().ssdp_response(ip);
      std::this_thread::sleep_for(std::chrono::milliseconds(20 + rng() % 80));
      sendto(sock, resp.data(), resp.size(), 0, (sockaddr *) &from, fl);
    }
    close(sock);
  }
}

void alexa_start(hub::Hub *hub, hub::IKeyValueStore *store, const std::string &iface) {
  uint8_t mac[6] = {0x02, 0, 0, 0, 0, 0x01};
  if (!iface_mac(iface, mac)) ESP_LOGW(TAG, "MAC di %s non trovato: uso un MAC fittizio", iface.c_str());
  alexa::core().init(hub, store, mac, [](const alexa::Action &a) {
    std::lock_guard<std::mutex> l(s_mtx);
    if (s_queue.size() < 32) s_queue.push_back(a);
    s_cv.notify_one();
  });
  std::thread(worker).detach();
  std::thread(ssdp, iface).detach();
}

}  // namespace lh
