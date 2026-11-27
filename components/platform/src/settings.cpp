#include "platform/settings.h"
#include "cJSON.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "platform/nvs_store.h"

static const char *TAG = "settings";

namespace platform {

static Settings s_settings;
static NvsStore s_store("cfg");

Settings &settings() { return s_settings; }

bool settings_load() {
  std::string js;
  if (!s_store.get("settings", js)) return false;
  cJSON *o = cJSON_Parse(js.c_str());
  if (!o) return false;
  const char *t = cJSON_GetStringValue(cJSON_GetObjectItem(o, "token"));
  const char *m = cJSON_GetStringValue(cJSON_GetObjectItem(o, "bt_mac"));
  const cJSON *si = cJSON_GetObjectItem(o, "scan_interval");
  const cJSON *sw = cJSON_GetObjectItem(o, "scan_window");
  s_settings.token = t ? t : "";
  s_settings.bt_mac = m ? m : "";
  if (cJSON_IsNumber(si)) s_settings.scan_interval = (uint16_t) si->valueint;
  if (cJSON_IsNumber(sw)) s_settings.scan_window = (uint16_t) sw->valueint;
  cJSON_Delete(o);
  return true;
}

bool settings_save() {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "token", s_settings.token.c_str());
  cJSON_AddStringToObject(o, "bt_mac", s_settings.bt_mac.c_str());
  cJSON_AddNumberToObject(o, "scan_interval", s_settings.scan_interval);
  cJSON_AddNumberToObject(o, "scan_window", s_settings.scan_window);
  char *s = cJSON_PrintUnformatted(o);
  bool ok = s_store.set("settings", s);
  cJSON_free(s);
  cJSON_Delete(o);
  return ok;
}

void settings_apply_bt_mac() {
  if (s_settings.bt_mac.empty()) return;
  unsigned v[6];
  if (sscanf(s_settings.bt_mac.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) {
    ESP_LOGE(TAG, "bt_mac non valido: %s", s_settings.bt_mac.c_str());
    return;
  }
  uint8_t mac[6];
  for (int i = 0; i < 6; ++i) mac[i] = (uint8_t) v[i];
  esp_err_t err = esp_iface_mac_addr_set(mac, ESP_MAC_BT);
  ESP_LOGW(TAG, "MAC Bluetooth pubblico forzato a %s: %s", s_settings.bt_mac.c_str(), esp_err_to_name(err));
}

}  // namespace platform
