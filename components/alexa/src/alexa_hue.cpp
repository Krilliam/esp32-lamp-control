// Adattatore ESP32 del bridge Hue emulato: coda FreeRTOS, task SSDP (lwIP) e handler esp_http_server.
// La logica è in hue_core.cpp (comune con la versione Linux).
#include "alexa/alexa_hue.h"

#include <cstring>
#include "alexa/hue_core.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "platform/wifi.h"

static const char *TAG = "alexa";

namespace alexa {

static QueueHandle_t s_queue = nullptr;

bool enabled() { return core().enabled(); }
std::string config_json() { return core().config_json(); }
bool set_config(const cJSON *body, std::string &err) { return core().set_config(body, err); }

static void worker(void *) {
  Action a;
  for (;;)
    if (xQueueReceive(s_queue, &a, portMAX_DELAY) == pdTRUE) core().run_action(a);
}

static void ssdp_task(void *) {
  for (;;) {
    while (!platform::wifi_status().sta_connected) vTaskDelay(pdMS_TO_TICKS(1000));
    std::string ip = platform::wifi_status().ip;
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
      ESP_LOGE(TAG, "SSDP: impossibile ascoltare su 1900");
      close(sock);
      vTaskDelay(pdMS_TO_TICKS(10000));
      continue;
    }
    timeval tv = {5, 0};
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    ESP_LOGI(TAG, "SSDP in ascolto (bridge Hue emulato su http://%s/description.xml)", ip.c_str());
    char buf[600];
    while (platform::wifi_status().sta_connected && platform::wifi_status().ip == ip) {
      sockaddr_in from;
      socklen_t fl = sizeof(from);
      int n = recvfrom(sock, buf, sizeof(buf) - 1, 0, (sockaddr *) &from, &fl);
      if (n <= 0 || !core().enabled()) continue;
      buf[n] = 0;
      if (!HueCore::is_hue_msearch(buf)) continue;
      std::string resp = core().ssdp_response(ip);
      vTaskDelay(pdMS_TO_TICKS(20 + (esp_random() % 80)));
      sendto(sock, resp.data(), resp.size(), 0, (sockaddr *) &from, fl);
    }
    close(sock);
  }
}

void begin(hub::Hub *hub, hub::IKeyValueStore *store) {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  s_queue = xQueueCreate(16, sizeof(Action));
  core().init(hub, store, mac, [](const Action &a) {
    if (xQueueSend(s_queue, &a, 0) != pdTRUE) ESP_LOGW(TAG, "coda comandi piena");
  });
  xTaskCreate(worker, "alexa_tx", 4096, nullptr, 4, nullptr);
  xTaskCreate(ssdp_task, "ssdp", 3584, nullptr, 3, nullptr);
}

// ------------------------------------------------------------------ HTTP

static esp_err_t send(httpd_req_t *req, const char *type, const std::string &body) {
  httpd_resp_set_type(req, type);
  return httpd_resp_send(req, body.data(), body.size());
}

static std::string body_of(httpd_req_t *req) {
  std::string b;
  if (req->content_len == 0 || req->content_len > 1024) return b;
  b.resize(req->content_len);
  size_t got = 0;
  while (got < req->content_len) {
    int r = httpd_req_recv(req, &b[got], req->content_len - got);
    if (r <= 0) break;
    got += r;
  }
  b.resize(got);
  return b;
}

esp_err_t http_description(httpd_req_t *req) {
  if (!enabled()) return httpd_resp_send_404(req);
  return send(req, "text/xml", core().description_xml(platform::wifi_status().ip));
}

esp_err_t http_register(httpd_req_t *req) {
  if (!enabled()) return httpd_resp_send_404(req);
  return send(req, "application/json", core().register_response(body_of(req)));
}

esp_err_t http_get(httpd_req_t *req) {
  if (!enabled()) return httpd_resp_send_404(req);
  return send(req, "application/json", core().handle_get(req->uri));
}

esp_err_t http_put(httpd_req_t *req) {
  if (!enabled()) return httpd_resp_send_404(req);
  return send(req, "application/json", core().handle_put(req->uri, body_of(req)));
}

}  // namespace alexa
