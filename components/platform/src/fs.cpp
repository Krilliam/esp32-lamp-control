#include "platform/fs.h"
#include "esp_littlefs.h"
#include "esp_log.h"

static const char *TAG = "fs";

namespace platform {

static bool s_mounted = false;

bool fs_mount() {
  esp_vfs_littlefs_conf_t conf = {};
  conf.base_path = "/www";
  conf.partition_label = "littlefs";
  conf.format_if_mount_failed = false;  // la partizione si carica con "pio run -t uploadfs"
  conf.dont_mount = false;
  esp_err_t err = esp_vfs_littlefs_register(&conf);
  if (err != ESP_OK) {
    ESP_LOGW(TAG, "LittleFS non montato (%s): carica la pagina con 'pio run -t uploadfs'", esp_err_to_name(err));
    return false;
  }
  size_t total = 0, used = 0;
  esp_littlefs_info("littlefs", &total, &used);
  ESP_LOGI(TAG, "LittleFS montato su /www: %u/%u KB usati", (unsigned) (used / 1024), (unsigned) (total / 1024));
  s_mounted = true;
  return true;
}

bool fs_mounted() { return s_mounted; }

void fs_unmount() {
  if (s_mounted) esp_vfs_littlefs_unregister("littlefs");
  s_mounted = false;
}

}  // namespace platform
