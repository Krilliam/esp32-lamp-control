// Aggiornamento via web: firmware (partizione OTA successiva) oppure filesystem LittleFS.
//   POST /api/ota            corpo = firmware.bin   (pio: .pio/build/esp32dev/firmware.bin)
//   POST /api/ota?target=fs  corpo = littlefs.bin   (pio run -t buildfs: .pio/build/esp32dev/littlefs.bin)
#include <memory>
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "http_util.h"
#include "platform/fs.h"
#include "routes.h"

static const char *TAG = "ota";

namespace webui {

static esp_err_t h_ota(httpd_req_t *req) {
  if (!authorized(req)) return send_unauthorized(req);
  std::string target;
  bool fs = query_param(req, "target", target) && target == "fs";
  size_t total = req->content_len;
  if (total == 0) return send_error(req, 400, "file vuoto");

  const esp_partition_t *part = nullptr;
  esp_ota_handle_t ota = 0;
  if (fs) {
    part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "littlefs");
    if (!part) return send_error(req, 500, "partizione littlefs non trovata");
    if (total > part->size) return send_error(req, 413, "immagine più grande della partizione");
    platform::fs_unmount();
    if (esp_partition_erase_range(part, 0, part->size) != ESP_OK) return send_error(req, 500, "cancellazione fallita");
  } else {
    part = esp_ota_get_next_update_partition(nullptr);
    if (!part) return send_error(req, 500, "nessuna partizione OTA");
    if (total > part->size) return send_error(req, 413, "firmware più grande della partizione");
    if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) return send_error(req, 500, "esp_ota_begin fallita");
  }
  ESP_LOGW(TAG, "aggiornamento %s: %u byte su '%s'", fs ? "filesystem" : "firmware", (unsigned) total, part->label);

  std::unique_ptr<char[]> buf(new char[4096]);
  size_t done = 0;
  int last_pct = -10;
  while (done < total) {
    int r = httpd_req_recv(req, buf.get(), total - done > 4096 ? 4096 : total - done);
    if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (r <= 0) {
      if (!fs) esp_ota_abort(ota);
      ESP_LOGE(TAG, "ricezione interrotta a %u byte", (unsigned) done);
      return ESP_FAIL;
    }
    esp_err_t err = fs ? esp_partition_write(part, done, buf.get(), r) : esp_ota_write(ota, buf.get(), r);
    if (err != ESP_OK) {
      if (!fs) esp_ota_abort(ota);
      ESP_LOGE(TAG, "scrittura fallita: %s", esp_err_to_name(err));
      return send_error(req, 500, "scrittura fallita");
    }
    done += r;
    int pct = (int) (done * 100 / total);
    if (pct - last_pct >= 10) {
      ESP_LOGI(TAG, "%d%%", pct);
      last_pct = pct;
    }
  }
  if (fs) {
    platform::fs_mount();
    ESP_LOGW(TAG, "filesystem aggiornato");
    return send_json(req, 200, std::string("{\"ok\":true,\"reboot\":false}"));
  }
  esp_err_t err = esp_ota_end(ota);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "immagine non valida: %s", esp_err_to_name(err));
    return send_error(req, 400, "immagine firmware non valida");
  }
  esp_ota_set_boot_partition(part);
  ESP_LOGW(TAG, "firmware aggiornato, riavvio");
  send_json(req, 200, std::string("{\"ok\":true,\"reboot\":true}"));
  schedule_reboot();
  return ESP_OK;
}

void register_ota_routes() { add_route("/api/ota", HTTP_POST, h_ota); }

}  // namespace webui
