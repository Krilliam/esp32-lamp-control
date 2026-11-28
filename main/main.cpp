// Hub telecomandi BLE per plafoniere — punto di ingresso.
// Qui si fa solo il "cablaggio": la logica è in components/hub, l'hardware in ble_radio/platform.
#include "alexa/alexa_hue.h"
#include "ble_radio/nimble_radio.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_random.h"
#include "hub/hub.h"
#include "hub/random.h"
#include "nvs_flash.h"
#include "platform/fs.h"
#include "platform/logbuf.h"
#include "platform/nvs_store.h"
#include "platform/settings.h"
#include "platform/wifi.h"
#include "webui/server.h"

static const char *TAG = "main";

static ble_radio::NimbleRadio s_radio;
static platform::NvsStore s_store("hub");
static hub::Hub *s_hub = nullptr;

static int64_t now_ms() { return esp_timer_get_time() / 1000; }

// Svuota la coda dei pacchetti ricevuti e li passa all'hub
static void hub_task(void *) {
  hub::AdvPacket p;
  int64_t last_tick = 0;
  bool marked_valid = false;
  for (;;) {
    if (s_radio.receive(p, pdMS_TO_TICKS(50))) s_hub->process_adv(p);
    int64_t t = now_ms();
    if (t - last_tick >= 100) {
      s_hub->tick();
      last_tick = t;
    }
    // Dopo 30 s di funzionamento il firmware è considerato buono (annulla il rollback OTA)
    if (!marked_valid && t > 30000) {
      esp_ota_mark_app_valid_cancel_rollback();
      marked_valid = true;
    }
  }
}

extern "C" void app_main(void) {
  platform::logbuf_init();
  const esp_app_desc_t *app = esp_app_get_description();
  ESP_LOGI(TAG, "=== Hub telecomandi lampade %s (IDF %s) ===", app->version, app->idf_ver);

  esp_err_t err = nvs_flash_init();
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    ESP_LOGW(TAG, "NVS da reinizializzare");
    nvs_flash_erase();
    nvs_flash_init();
  }

  platform::settings_load();
  platform::fs_mount();
  platform::wifi_start("lampade");

  hub::random32 = esp_random;
  s_hub = new hub::Hub(s_radio, s_store, now_ms);
  s_hub->begin();

  ble_radio::ScanParams sp;
  sp.interval_ms = platform::settings().scan_interval;
  sp.window_ms = platform::settings().scan_window;
  platform::settings_apply_bt_mac();  // prima di inizializzare il Bluetooth
  if (!s_radio.begin(sp)) ESP_LOGE(TAG, "radio BLE non avviata");
  xTaskCreatePinnedToCore(hub_task, "hub", 6144, nullptr, 5, nullptr, tskNO_AFFINITY);

  alexa::begin(s_hub, &s_store);  // Alexa locale (bridge Philips Hue emulato)

  webui::Context ctx;
  ctx.hub = s_hub;
  ctx.radio = &s_radio;
  ctx.fw_version = app->version;
  webui::start(ctx);
}
