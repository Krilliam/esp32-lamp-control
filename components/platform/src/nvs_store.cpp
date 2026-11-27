#include "platform/nvs_store.h"
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "nvs";

namespace platform {

bool NvsStore::get(const std::string &key, std::string &value) {
  nvs_handle_t h;
  if (nvs_open(ns_, NVS_READONLY, &h) != ESP_OK) return false;
  size_t len = 0;
  bool ok = false;
  if (nvs_get_blob(h, key.c_str(), nullptr, &len) == ESP_OK) {
    value.resize(len);
    ok = nvs_get_blob(h, key.c_str(), &value[0], &len) == ESP_OK;
  }
  nvs_close(h);
  return ok;
}

bool NvsStore::set(const std::string &key, const std::string &value) {
  nvs_handle_t h;
  if (nvs_open(ns_, NVS_READWRITE, &h) != ESP_OK) return false;
  esp_err_t err = nvs_set_blob(h, key.c_str(), value.data(), value.size());
  if (err == ESP_OK) err = nvs_commit(h);
  nvs_close(h);
  if (err != ESP_OK) ESP_LOGE(TAG, "scrittura '%s' (%u byte) fallita: %s", key.c_str(), (unsigned) value.size(), esp_err_to_name(err));
  return err == ESP_OK;
}

bool NvsStore::erase(const std::string &key) {
  nvs_handle_t h;
  if (nvs_open(ns_, NVS_READWRITE, &h) != ESP_OK) return false;
  esp_err_t err = nvs_erase_key(h, key.c_str());
  nvs_commit(h);
  nvs_close(h);
  return err == ESP_OK;
}

bool NvsStore::erase_all() {
  nvs_handle_t h;
  if (nvs_open(ns_, NVS_READWRITE, &h) != ESP_OK) return false;
  esp_err_t err = nvs_erase_all(h);
  nvs_commit(h);
  nvs_close(h);
  return err == ESP_OK;
}

}  // namespace platform
