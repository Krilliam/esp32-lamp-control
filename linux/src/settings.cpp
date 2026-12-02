#include "settings.h"
#include "cJSON.h"
#include "file_store.h"

namespace lh {

static Settings s_settings;
static std::string s_path;

Settings &settings() { return s_settings; }

bool settings_load(const std::string &data_dir) {
  s_path = data_dir + "/settings.json";
  std::string js;
  if (!read_file(s_path, js)) return false;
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
  const cJSON *sl = cJSON_GetObjectItem(o, "scan_lite");
  if (cJSON_IsBool(sl)) {
    s_settings.scan_lite = cJSON_IsTrue(sl);
  } else if (s_settings.scan_interval == 50 && s_settings.scan_window == 30) {
    // file delle versioni precedenti con i vecchi valori predefiniti (60% di ascolto): passa ai nuovi
    s_settings.scan_interval = 200;
    s_settings.scan_lite = true;
  }
  cJSON_Delete(o);
  return true;
}

bool settings_save() {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "token", s_settings.token.c_str());
  cJSON_AddStringToObject(o, "bt_mac", s_settings.bt_mac.c_str());
  cJSON_AddNumberToObject(o, "scan_interval", s_settings.scan_interval);
  cJSON_AddNumberToObject(o, "scan_window", s_settings.scan_window);
  cJSON_AddBoolToObject(o, "scan_lite", s_settings.scan_lite);
  char *s = cJSON_Print(o);
  bool ok = write_file_atomic(s_path, s);
  cJSON_free(s);
  cJSON_Delete(o);
  return ok;
}

}  // namespace lh
