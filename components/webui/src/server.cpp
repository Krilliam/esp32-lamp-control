#include "webui/server.h"

#include <sys/stat.h>
#include <cstdio>
#include <cstring>
#include "ble_radio/nimble_radio.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "alexa/alexa_hue.h"
#include "http_util.h"
#include "platform/fs.h"
#include "platform/logbuf.h"
#include "platform/settings.h"
#include "platform/wifi.h"
#include "routes.h"
#include "setup_page.h"

static const char *TAG = "web";

namespace webui {

Context g_ctx;

// ------------------------------------------------------------------ helpers

static bool is_captive_request(httpd_req_t *req) {
  auto st = platform::wifi_status();
  if (!st.ap_active) return false;
  char host[64] = {0};
  if (httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host)) != ESP_OK) return false;
  // Richieste dirette all'IP dell'AP, all'IP in STA o a lampade.local: nessun redirect
  if (strncmp(host, "192.168.4.1", 11) == 0) return false;
  if (!st.ip.empty() && strncmp(host, st.ip.c_str(), st.ip.size()) == 0) return false;
  if (strstr(host, ".local")) return false;
  return true;
}

static esp_err_t redirect_to_setup(httpd_req_t *req) {
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/setup");
  return httpd_resp_send(req, nullptr, 0);
}

static const char *mime_for(const char *path) {
  const char *ext = strrchr(path, '.');
  if (!ext) return "application/octet-stream";
  if (!strcmp(ext, ".html")) return "text/html; charset=utf-8";
  if (!strcmp(ext, ".js")) return "application/javascript";
  if (!strcmp(ext, ".css")) return "text/css";
  if (!strcmp(ext, ".json")) return "application/json";
  if (!strcmp(ext, ".svg")) return "image/svg+xml";
  if (!strcmp(ext, ".png")) return "image/png";
  if (!strcmp(ext, ".ico")) return "image/x-icon";
  return "application/octet-stream";
}

static esp_err_t serve_file(httpd_req_t *req, const char *uri) {
  char path[160];
  const char *q = strchr(uri, '?');
  size_t ulen = q ? (size_t) (q - uri) : strlen(uri);
  if (ulen > 100 || memmem(uri, ulen, "..", 2)) return send_error(req, 400, "percorso non valido");
  snprintf(path, sizeof(path), "/www%.*s", (int) ulen, uri);
  if (path[strlen(path) - 1] == '/') strlcat(path, "index.html", sizeof(path));

  const char *mime = mime_for(path);
  char gz[170];
  snprintf(gz, sizeof(gz), "%s.gz", path);
  struct stat stt;
  const char *real = nullptr;
  bool gzip = false;
  if (stat(gz, &stt) == 0) {
    real = gz;
    gzip = true;
  } else if (stat(path, &stt) == 0) {
    real = path;
  }
  if (!real) return httpd_resp_send_404(req);
  FILE *f = fopen(real, "rb");
  if (!f) return httpd_resp_send_404(req);
  httpd_resp_set_type(req, mime);
  if (gzip) httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
  char buf[1024];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
    if (httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
      fclose(f);
      httpd_resp_send_chunk(req, nullptr, 0);
      return ESP_FAIL;
    }
  }
  fclose(f);
  return httpd_resp_send_chunk(req, nullptr, 0);
}

// ------------------------------------------------------------------ handler base

static esp_err_t h_static(httpd_req_t *req) {
  if (is_captive_request(req)) return redirect_to_setup(req);
  if (!platform::fs_mounted() && (!strcmp(req->uri, "/") || !strncmp(req->uri, "/index.html", 11))) {
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, NOFS_HTML, HTTPD_RESP_USE_STRLEN);
  }
  return serve_file(req, req->uri);
}

static esp_err_t h_setup(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html; charset=utf-8");
  return httpd_resp_send(req, SETUP_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_captive_probe(httpd_req_t *req) {
  if (platform::wifi_status().ap_active) return redirect_to_setup(req);
  return httpd_resp_send_404(req);
}

static esp_err_t h_status(httpd_req_t *req) {
  cJSON *o = cJSON_CreateObject();
  auto st = platform::wifi_status();
  cJSON *w = cJSON_AddObjectToObject(o, "wifi");
  cJSON_AddBoolToObject(w, "connected", st.sta_connected);
  cJSON_AddStringToObject(w, "ssid", st.ssid.c_str());
  cJSON_AddStringToObject(w, "ip", st.ip.c_str());
  cJSON_AddNumberToObject(w, "rssi", st.rssi);
  cJSON_AddBoolToObject(w, "ap", st.ap_active);
  cJSON_AddStringToObject(w, "ap_ssid", st.ap_ssid.c_str());
  cJSON_AddStringToObject(o, "hostname", platform::wifi_hostname());
  cJSON_AddStringToObject(o, "version", g_ctx.fw_version);
  cJSON_AddNumberToObject(o, "uptime_s", (double) (esp_timer_get_time() / 1000000));
  cJSON_AddNumberToObject(o, "heap_free", (double) esp_get_free_heap_size());
  cJSON_AddNumberToObject(o, "heap_min", (double) esp_get_minimum_free_heap_size());
  cJSON *b = cJSON_AddObjectToObject(o, "ble");
  cJSON_AddBoolToObject(b, "ready", g_ctx.radio->ready());
  cJSON_AddBoolToObject(b, "busy", g_ctx.radio->busy());
  cJSON_AddStringToObject(b, "public_addr", g_ctx.radio->public_addr().str().c_str());
  cJSON_AddNumberToObject(b, "dropped", g_ctx.radio->dropped());
  cJSON_AddBoolToObject(o, "fs", platform::fs_mounted());
  cJSON_AddBoolToObject(o, "auth_required", !platform::settings().token.empty());
  cJSON_AddBoolToObject(o, "authorized", authorized(req));
  return send_json(req, 200, o);
}

static esp_err_t h_detected(httpd_req_t *req) {
  if (!authorized(req)) return send_unauthorized(req);
  std::string all;
  bool show_all = query_param(req, "all", all) && all == "1";
  return send_json(req, 200, g_ctx.hub->detected_json(show_all));
}

static esp_err_t h_detected_clear(httpd_req_t *req) {
  if (!authorized(req)) return send_unauthorized(req);
  g_ctx.hub->clear_detected();
  return send_json(req, 200, std::string("{\"ok\":true}"));
}

static esp_err_t h_log(httpd_req_t *req) {
  if (!authorized(req)) return send_unauthorized(req);
  std::string since;
  uint32_t s = query_param(req, "since", since) ? strtoul(since.c_str(), nullptr, 10) : 0;
  return send_json(req, 200, platform::logbuf_json(s));
}

// Il Wi-Fi si può configurare senza token solo quando l'AP di configurazione è attivo
static bool wifi_allowed(httpd_req_t *req) { return platform::wifi_status().ap_active || authorized(req); }

static esp_err_t h_wifi_scan(httpd_req_t *req) {
  if (!wifi_allowed(req)) return send_unauthorized(req);
  return send_json(req, 200, platform::wifi_scan_json());
}

static esp_err_t h_wifi_set(httpd_req_t *req) {
  if (!wifi_allowed(req)) return send_unauthorized(req);
  std::string body;
  if (!read_body(req, body, 512)) return send_error(req, 400, "corpo non valido");
  cJSON *j = cJSON_Parse(body.c_str());
  if (!j) return send_error(req, 400, "JSON non valido");
  const char *ssid = cJSON_GetStringValue(cJSON_GetObjectItem(j, "ssid"));
  const char *pass = cJSON_GetStringValue(cJSON_GetObjectItem(j, "pass"));
  bool ok = ssid && platform::wifi_set_credentials(ssid, pass ? pass : "");
  cJSON_Delete(j);
  if (!ok) return send_error(req, 400, "SSID o password non validi");
  return send_json(req, 200, std::string("{\"ok\":true}"));
}

static void reboot_task(void *) {
  vTaskDelay(pdMS_TO_TICKS(700));
  esp_restart();
}

void schedule_reboot() { xTaskCreate(reboot_task, "reboot", 2048, nullptr, 5, nullptr); }

static esp_err_t h_reboot(httpd_req_t *req) {
  if (!authorized(req)) return send_unauthorized(req);
  ESP_LOGW(TAG, "riavvio richiesto dalla pagina web");
  schedule_reboot();
  return send_json(req, 200, std::string("{\"ok\":true}"));
}

// ------------------------------------------------------------------ registrazione

static httpd_handle_t s_server = nullptr;

void add_route(const char *uri, httpd_method_t method, esp_err_t (*fn)(httpd_req_t *)) {
  httpd_uri_t u = {};
  u.uri = uri;
  u.method = method;
  u.handler = fn;
  if (httpd_register_uri_handler(s_server, &u) != ESP_OK) ESP_LOGE(TAG, "registrazione %s fallita", uri);
}

bool start(const Context &ctx) {
  g_ctx = ctx;
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.max_uri_handlers = 60;
  cfg.stack_size = 8192;
  cfg.uri_match_fn = httpd_uri_match_wildcard;
  cfg.lru_purge_enable = true;
  cfg.max_open_sockets = 7;
  cfg.recv_wait_timeout = 10;
  cfg.send_wait_timeout = 10;
  if (httpd_start(&s_server, &cfg) != ESP_OK) {
    ESP_LOGE(TAG, "avvio server HTTP fallito");
    return false;
  }
  add_route("/api/status", HTTP_GET, h_status);
  add_route("/api/detected", HTTP_GET, h_detected);
  add_route("/api/detected/clear", HTTP_POST, h_detected_clear);
  add_route("/api/log", HTTP_GET, h_log);
  add_route("/api/wifi/scan", HTTP_GET, h_wifi_scan);
  add_route("/api/wifi", HTTP_POST, h_wifi_set);
  add_route("/api/reboot", HTTP_POST, h_reboot);
  register_api_routes();  // telecomandi, pulsanti, press, ... (routes_api.cpp)
  register_ota_routes();
  add_route("/setup", HTTP_GET, h_setup);
  add_route("/generate_204", HTTP_GET, h_captive_probe);
  add_route("/hotspot-detect.html", HTTP_GET, h_captive_probe);
  add_route("/connecttest.txt", HTTP_GET, h_captive_probe);
  add_route("/ncsi.txt", HTTP_GET, h_captive_probe);
  // Alexa: API Philips Hue emulata (dopo le nostre /api/..., che hanno la precedenza)
  add_route("/description.xml", HTTP_GET, alexa::http_description);
  add_route("/api", HTTP_POST, alexa::http_register);
  add_route("/api/", HTTP_POST, alexa::http_register);
  add_route("/api/*", HTTP_PUT, alexa::http_put);
  add_route("/api/*", HTTP_GET, alexa::http_get);
  add_route("/*", HTTP_GET, h_static);  // ultimo: file statici da LittleFS
  ESP_LOGI(TAG, "server HTTP avviato sulla porta 80");
  return true;
}

}  // namespace webui
