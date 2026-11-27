#include "platform/wifi.h"
#include <cstring>
#include "cJSON.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_sntp.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "nvs.h"

static const char *TAG = "wifi";

namespace platform {

static esp_netif_t *s_sta = nullptr, *s_ap = nullptr;
static bool s_connected = false, s_ap_on = false, s_have_creds = false, s_mdns_started = false;
static char s_ip[16] = "";
static char s_ap_ssid[33] = "";
static char s_hostname[32] = "lampade";
static int s_retries = 0;
static int64_t s_got_ip_ms = 0;
static TaskHandle_t s_dns_task = nullptr;

static int64_t now_ms() { return esp_timer_get_time() / 1000; }

// ------------------------------------------------------------- captive DNS
// Risponde a ogni query A con l'IP dell'AP (192.168.4.1): i telefoni aprono il portale.
static void dns_task(void *) {
  int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  sockaddr_in addr = {};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(53);
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  if (bind(sock, (sockaddr *) &addr, sizeof(addr)) < 0) {
    ESP_LOGE(TAG, "DNS bind fallito");
    close(sock);
    s_dns_task = nullptr;
    vTaskDelete(nullptr);
  }
  uint8_t buf[512];
  for (;;) {
    sockaddr_in from;
    socklen_t fl = sizeof(from);
    int n = recvfrom(sock, buf, sizeof(buf) - 16, 0, (sockaddr *) &from, &fl);
    if (n < 12) continue;
    // Trova la fine della domanda (QNAME + QTYPE + QCLASS)
    int p = 12;
    while (p < n && buf[p]) p += buf[p] + 1;
    p += 5;
    if (p > n) continue;
    buf[2] = 0x81;  // risposta, ricorsione disponibile
    buf[3] = 0x80;
    buf[6] = 0;     // ANCOUNT = 1
    buf[7] = 1;
    buf[8] = buf[9] = buf[10] = buf[11] = 0;
    uint8_t ans[16] = {0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, 192, 168, 4, 1};
    esp_netif_ip_info_t ip;
    if (s_ap && esp_netif_get_ip_info(s_ap, &ip) == ESP_OK) memcpy(&ans[12], &ip.ip.addr, 4);
    memcpy(buf + p, ans, sizeof(ans));
    sendto(sock, buf, p + sizeof(ans), 0, (sockaddr *) &from, fl);
  }
}

static void start_ap() {
  if (s_ap_on) return;
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  snprintf(s_ap_ssid, sizeof(s_ap_ssid), "Lampade-Setup-%02X%02X", mac[4], mac[5]);
  wifi_config_t ap = {};
  strncpy((char *) ap.ap.ssid, s_ap_ssid, sizeof(ap.ap.ssid));
  ap.ap.ssid_len = strlen(s_ap_ssid);
  ap.ap.channel = 1;
  ap.ap.max_connection = 4;
  ap.ap.authmode = WIFI_AUTH_OPEN;
  esp_wifi_set_mode(s_have_creds ? WIFI_MODE_APSTA : WIFI_MODE_AP);
  esp_wifi_set_config(WIFI_IF_AP, &ap);
  s_ap_on = true;
  if (!s_dns_task) xTaskCreate(dns_task, "dns", 3072, nullptr, 3, &s_dns_task);
  ESP_LOGW(TAG, "captive portal attivo: collegati alla rete '%s' e apri http://192.168.4.1/setup", s_ap_ssid);
}

static void stop_ap() {
  if (!s_ap_on) return;
  esp_wifi_set_mode(WIFI_MODE_STA);
  s_ap_on = false;
  ESP_LOGI(TAG, "access point di configurazione spento");
}

static void start_sntp() {
  static bool started = false;
  if (started) return;
  started = true;
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);  // Italia
  tzset();
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setservername(0, "pool.ntp.org");
  esp_sntp_init();
}

static void start_mdns() {
  start_sntp();
  if (s_mdns_started) return;
  if (mdns_init() != ESP_OK) return;
  mdns_hostname_set(s_hostname);
  mdns_instance_name_set("Hub telecomandi lampade");
  mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
  s_mdns_started = true;
  ESP_LOGI(TAG, "mDNS: http://%s.local", s_hostname);
}

static void on_event(void *, esp_event_base_t base, int32_t id, void *data) {
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    if (s_have_creds) esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    auto *d = (wifi_event_sta_disconnected_t *) data;
    if (s_connected) ESP_LOGW(TAG, "disconnesso (motivo %d)", d->reason);
    s_connected = false;
    s_ip[0] = 0;
    s_retries++;
    if (s_retries == 5 && !s_ap_on) {
      ESP_LOGW(TAG, "impossibile connettersi alla rete salvata: apro il captive portal");
      start_ap();
    }
    if (s_have_creds) esp_wifi_connect();  // ritenta sempre (anche con l'AP acceso)
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    auto *e = (ip_event_got_ip_t *) data;
    snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
    s_connected = true;
    s_retries = 0;
    s_got_ip_ms = now_ms();
    ESP_LOGI(TAG, "connesso, IP %s  ->  http://%s/  oppure  http://%s.local/", s_ip, s_ip, s_hostname);
    start_mdns();
  }
}

// Spegne l'AP 2 minuti dopo la connessione (lascia il tempo di leggere il nuovo IP nel portale)
static void ap_watch_task(void *) {
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(5000));
    if (s_ap_on && s_connected && now_ms() - s_got_ip_ms > 120000) stop_ap();
  }
}

void wifi_start(const char *hostname) {
  if (hostname && *hostname) strncpy(s_hostname, hostname, sizeof(s_hostname) - 1);
  esp_netif_init();
  esp_event_loop_create_default();
  s_sta = esp_netif_create_default_wifi_sta();
  s_ap = esp_netif_create_default_wifi_ap();
  esp_netif_set_hostname(s_sta, s_hostname);
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr);

  wifi_config_t sta = {};
  nvs_handle_t h;
  if (nvs_open("wifi", NVS_READONLY, &h) == ESP_OK) {
    size_t l = sizeof(sta.sta.ssid);
    if (nvs_get_str(h, "ssid", (char *) sta.sta.ssid, &l) == ESP_OK && sta.sta.ssid[0]) s_have_creds = true;
    l = sizeof(sta.sta.password);
    nvs_get_str(h, "pass", (char *) sta.sta.password, &l);
    nvs_close(h);
  }
  if (s_have_creds) {
    sta.sta.threshold.authmode = WIFI_AUTH_OPEN;
    sta.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    sta.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &sta);
    ESP_LOGI(TAG, "connessione a '%s'...", (char *) sta.sta.ssid);
  } else {
    ESP_LOGW(TAG, "nessuna rete Wi-Fi configurata");
    start_ap();
  }
  // Necessario con BLE attivo: il modem sleep permette la coesistenza radio
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
  esp_wifi_start();
  xTaskCreate(ap_watch_task, "ap_watch", 2048, nullptr, 2, nullptr);
}

WifiStatus wifi_status() {
  WifiStatus s;
  s.sta_connected = s_connected;
  s.ap_active = s_ap_on;
  s.ip = s_ip;
  s.ap_ssid = s_ap_on ? s_ap_ssid : "";
  wifi_config_t c;
  if (esp_wifi_get_config(WIFI_IF_STA, &c) == ESP_OK) s.ssid = (char *) c.sta.ssid;
  wifi_ap_record_t ap;
  if (s_connected && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) s.rssi = ap.rssi;
  return s;
}

bool wifi_set_credentials(const std::string &ssid, const std::string &pass) {
  if (ssid.empty() || ssid.size() > 32 || pass.size() > 63) return false;
  nvs_handle_t h;
  if (nvs_open("wifi", NVS_READWRITE, &h) != ESP_OK) return false;
  nvs_set_str(h, "ssid", ssid.c_str());
  nvs_set_str(h, "pass", pass.c_str());
  nvs_commit(h);
  nvs_close(h);
  wifi_config_t sta = {};
  strncpy((char *) sta.sta.ssid, ssid.c_str(), sizeof(sta.sta.ssid));
  strncpy((char *) sta.sta.password, pass.c_str(), sizeof(sta.sta.password));
  sta.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
  sta.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  s_have_creds = true;
  s_retries = 0;
  if (s_ap_on) esp_wifi_set_mode(WIFI_MODE_APSTA);
  esp_wifi_disconnect();
  esp_wifi_set_config(WIFI_IF_STA, &sta);
  esp_wifi_connect();
  ESP_LOGI(TAG, "nuove credenziali salvate, connessione a '%s'", ssid.c_str());
  return true;
}

std::string wifi_scan_json() {
  wifi_scan_config_t sc = {};
  sc.show_hidden = false;
  cJSON *root = cJSON_CreateObject();
  cJSON *arr = cJSON_AddArrayToObject(root, "networks");
  if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
    uint16_t n = 20;
    wifi_ap_record_t recs[20];
    esp_wifi_scan_get_ap_records(&n, recs);
    for (int i = 0; i < n; ++i) {
      if (!recs[i].ssid[0]) continue;
      cJSON *o = cJSON_CreateObject();
      cJSON_AddStringToObject(o, "ssid", (char *) recs[i].ssid);
      cJSON_AddNumberToObject(o, "rssi", recs[i].rssi);
      cJSON_AddBoolToObject(o, "secure", recs[i].authmode != WIFI_AUTH_OPEN);
      cJSON_AddItemToArray(arr, o);
    }
  }
  char *s = cJSON_PrintUnformatted(root);
  std::string out = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(root);
  return out;
}

const char *wifi_hostname() { return s_hostname; }

}  // namespace platform
