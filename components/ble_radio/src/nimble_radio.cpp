// Backend radio con NimBLE.
//
// Punto delicato: il telecomando "GM-2.4G" trasmette con indirizzo 73:70:65:65:64:6D.
// I 2 bit alti di 0x73 sono 01 = formato "resolvable private address", che NimBLE
// rifiuta in ble_hs_id_set_rnd() (accetta solo static 11 e non-resolvable 00).
// Il controller invece accetta qualunque valore nel comando HCI LE_Set_Random_Address,
// quindi lo inviamo direttamente con ble_hs_hci_util_set_random_addr() (funzione interna
// di NimBLE, non static, presente in tutte le versioni IDF 5.x). L'host continua a credere
// di avere il nostro indirizzo statico, cosa che serve solo a far passare i controlli
// di ble_gap_adv_start(BLE_OWN_ADDR_RANDOM).
#include "ble_radio/nimble_radio.h"

#include <cstring>
#include "esp_bt.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

extern "C" int ble_hs_hci_util_set_random_addr(const uint8_t *addr);

static const char *TAG = "radio";

namespace ble_radio {

static NimbleRadio *s_self = nullptr;

static inline void to_nimble(const hub::BdAddr &a, uint8_t *out) {
  for (int i = 0; i < 6; ++i) out[i] = a.b[5 - i];
}
static inline hub::BdAddr from_nimble(const uint8_t *v) {
  hub::BdAddr a;
  for (int i = 0; i < 6; ++i) a.b[i] = v[5 - i];
  return a;
}

static int gap_event_cb(struct ble_gap_event *ev, void *) {
  switch (ev->type) {
    case BLE_GAP_EVENT_DISC:
      s_self->on_disc(&ev->disc);
      break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
      s_self->on_disc_complete();
      break;
    default:
      break;
  }
  return 0;
}

static void host_task(void *) {
  nimble_port_run();  // ritorna solo con nimble_port_stop()
  nimble_port_freertos_deinit();
}

bool NimbleRadio::begin(const ScanParams &sp) {
  s_self = this;
  scan_params_ = sp;
  rx_q_ = xQueueCreate(48, sizeof(hub::AdvPacket));
  tx_q_ = xQueueCreate(1, sizeof(hub::TxPlan *));

  esp_err_t err = nimble_port_init();  // inizializza anche il controller (IDF >= 5.0)
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "nimble_port_init fallita: %s", esp_err_to_name(err));
    return false;
  }
  ble_hs_cfg.sync_cb = [] { s_self->on_sync(); };
  ble_hs_cfg.reset_cb = [](int r) { s_self->on_reset(r); };
  nimble_port_freertos_init(host_task);
  xTaskCreatePinnedToCore(tx_task_entry, "ble_tx", 4096, this, 6, nullptr, tskNO_AFFINITY);
  return true;
}

void NimbleRadio::on_reset(int reason) {
  ESP_LOGW(TAG, "reset dello stack BLE, motivo=%d", reason);
  synced_ = false;
  scanning_ = false;
}

void NimbleRadio::on_sync() {
  ble_hs_util_ensure_addr(0);
  uint8_t pub[6] = {0};
  if (ble_hs_id_copy_addr(BLE_ADDR_PUBLIC, pub, nullptr) == 0) public_addr_ = from_nimble(pub);

  // Indirizzo random statico "nostro" (usato quando non cloniamo un telecomando)
  ble_addr_t rnd;
  if (ble_hs_id_gen_rnd(0, &rnd) == 0 && ble_hs_id_set_rnd(rnd.val) == 0) {
    memcpy(own_static_, rnd.val, 6);
    memcpy(ctrl_random_, rnd.val, 6);
  }
  // Potenza massima in advertising (le plafoniere sono spesso lontane)
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P9);
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, ESP_PWR_LVL_P9);

  synced_ = true;
  ESP_LOGI(TAG, "BLE pronto. Indirizzo pubblico %s, random statico %s", public_addr_.str().c_str(),
           from_nimble(own_static_).str().c_str());
  start_scan();
}

bool NimbleRadio::start_scan() {
  if (!synced_) return false;
  struct ble_gap_disc_params p;
  memset(&p, 0, sizeof(p));
  p.itvl = (uint16_t) (scan_params_.interval_ms * 1000 / 625);
  p.window = (uint16_t) (scan_params_.window_ms * 1000 / 625);
  if (p.window > p.itvl) p.window = p.itvl;
  p.passive = 1;            // non inviamo SCAN_REQ: ascolto puro
  p.filter_duplicates = 0;  // vogliamo ogni pacchetto della raffica
  p.filter_policy = BLE_HCI_SCAN_FILT_NO_WL;
  p.limited = 0;
  int rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, BLE_HS_FOREVER, &p, gap_event_cb, nullptr);
  if (rc != 0 && rc != BLE_HS_EALREADY) {
    ESP_LOGE(TAG, "avvio scansione fallito rc=%d", rc);
    return false;
  }
  scanning_ = true;
  ESP_LOGI(TAG, "scansione passiva avviata (intervallo %u ms, finestra %u ms)", scan_params_.interval_ms,
           scan_params_.window_ms);
  return true;
}

void NimbleRadio::stop_scan() {
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  scanning_ = false;
}

void NimbleRadio::set_scan_params(const ScanParams &sp) {
  scan_params_ = sp;
  if (synced_ && !busy_) {
    stop_scan();
    start_scan();
  }
}

void NimbleRadio::on_disc_complete() {
  scanning_ = false;
  if (!scan_paused_ && !busy_) start_scan();
}

void NimbleRadio::on_disc(const void *d) {
  auto *desc = static_cast<const struct ble_gap_disc_desc *>(d);
  hub::AdvPacket p;
  p.addr = from_nimble(desc->addr.val);
  p.addr_type = (desc->addr.type == BLE_ADDR_PUBLIC || desc->addr.type == BLE_ADDR_PUBLIC_ID) ? hub::AddrType::Public
                                                                                               : hub::AddrType::Random;
  p.evt_type = desc->event_type;
  p.rssi = desc->rssi;
  p.len = desc->length_data > 31 ? 31 : desc->length_data;
  if (p.len) memcpy(p.data, desc->data, p.len);
  p.t_ms = esp_timer_get_time() / 1000;
  if (xQueueSend(rx_q_, &p, 0) != pdTRUE) dropped_++;
}

// ---------------------------------------------------------------- trasmissione

hub::TxResult NimbleRadio::transmit(const hub::TxPlan &plan, std::string *err) {
  if (!synced_) {
    if (err) *err = "radio BLE non pronta";
    return hub::TxResult::Error;
  }
  if (plan.frames.empty()) {
    if (err) *err = "nessun frame da trasmettere";
    return hub::TxResult::Error;
  }
  for (auto &f : plan.frames)
    if (f.adv.size() > BLE_HS_ADV_MAX_SZ) {
      if (err) *err = "frame più lungo di 31 byte";
      return hub::TxResult::Error;
    }
  if (plan.addr_mode == hub::TxAddrMode::Custom && plan.addr_type == hub::AddrType::Public &&
      plan.addr != public_addr_) {
    if (err)
      *err = "il telecomando usa un indirizzo PUBBLICO (" + plan.addr.str() +
             "): impostalo come MAC Bluetooth dell'ESP32 nelle impostazioni e riavvia";
    return hub::TxResult::Error;
  }
  bool expected = false;
  if (!busy_.compare_exchange_strong(expected, true)) return hub::TxResult::Busy;
  auto *copy = new hub::TxPlan(plan);
  if (xQueueSend(tx_q_, &copy, 0) != pdTRUE) {
    delete copy;
    busy_ = false;
    return hub::TxResult::Busy;
  }
  return hub::TxResult::Queued;
}

void NimbleRadio::tx_task_entry(void *arg) { static_cast<NimbleRadio *>(arg)->tx_task(); }

void NimbleRadio::tx_task() {
  for (;;) {
    hub::TxPlan *plan = nullptr;
    if (xQueueReceive(tx_q_, &plan, portMAX_DELAY) != pdTRUE || !plan) continue;
    run_plan(*plan);
    delete plan;
    busy_ = false;
  }
}

bool NimbleRadio::apply_address(const hub::TxPlan &plan, uint8_t *own_addr_type, std::string *err) {
  if (plan.addr_mode == hub::TxAddrMode::Custom && plan.addr_type == hub::AddrType::Public) {
    *own_addr_type = BLE_OWN_ADDR_PUBLIC;
    return true;
  }
  uint8_t want[6];
  if (plan.addr_mode == hub::TxAddrMode::Custom)
    to_nimble(plan.addr, want);
  else
    memcpy(want, own_static_, 6);
  *own_addr_type = BLE_OWN_ADDR_RANDOM;
  if (memcmp(want, ctrl_random_, 6) == 0) return true;
  // HCI diretto: nessun controllo sul formato (vedi commento in testa al file)
  int rc = ble_hs_hci_util_set_random_addr(want);
  if (rc != 0) {
    if (err) *err = "LE_Set_Random_Address rifiutato dal controller, rc=" + std::to_string(rc);
    ESP_LOGE(TAG, "impostazione indirizzo %s fallita rc=%d", from_nimble(want).str().c_str(), rc);
    return false;
  }
  memcpy(ctrl_random_, want, 6);
  ESP_LOGI(TAG, "indirizzo random del controller = %s (%s)", from_nimble(want).str().c_str(),
           from_nimble(want).random_kind());
  return true;
}

void NimbleRadio::run_plan(const hub::TxPlan &plan) {
  int64_t t0 = esp_timer_get_time();
  scan_paused_ = true;
  stop_scan();

  uint8_t own_type = BLE_OWN_ADDR_RANDOM;
  std::string err;
  if (!apply_address(plan, &own_type, &err)) {
    ESP_LOGE(TAG, "TX '%s' annullata: %s", plan.label.c_str(), err.c_str());
    scan_paused_ = false;
    start_scan();
    return;
  }

  struct ble_gap_adv_params ap;
  memset(&ap, 0, sizeof(ap));
  ap.conn_mode = BLE_GAP_CONN_MODE_NON;  // ADV_NONCONN_IND, come il telecomando originale
  ap.disc_mode = BLE_GAP_DISC_MODE_NON;
  uint16_t itvl = (uint16_t) ((uint32_t) (plan.interval_ms < 20 ? 20 : plan.interval_ms) * 1000 / 625);
  ap.itvl_min = itvl;
  ap.itvl_max = itvl;
  ap.channel_map = 0;  // 37, 38, 39

  int sent_frames = 0;
  for (int r = 0; r < (plan.repeats ? plan.repeats : 1); ++r) {
    for (auto &f : plan.frames) {
      int rc = ble_gap_adv_set_data(f.adv.data(), (int) f.adv.size());
      if (rc != 0) {
        ESP_LOGE(TAG, "adv_set_data rc=%d", rc);
        continue;
      }
      rc = ble_gap_adv_start(own_type, nullptr, BLE_HS_FOREVER, &ap, gap_event_cb, nullptr);
      if (rc != 0) {
        ESP_LOGE(TAG, "adv_start rc=%d", rc);
        continue;
      }
      vTaskDelay(pdMS_TO_TICKS(f.duration_ms ? f.duration_ms : 100));
      ble_gap_adv_stop();
      sent_frames++;
    }
    if (plan.gap_ms && r + 1 < plan.repeats) vTaskDelay(pdMS_TO_TICKS(plan.gap_ms));
  }
  scan_paused_ = false;
  start_scan();
  ESP_LOGI(TAG, "TX '%s': %d frame, %d ripetizioni, intervallo %u ms, da %s (%s) in %lld ms", plan.label.c_str(),
           sent_frames, plan.repeats, plan.interval_ms,
           plan.addr_mode == hub::TxAddrMode::Custom ? plan.addr.str().c_str() : "indirizzo ESP",
           own_type == BLE_OWN_ADDR_PUBLIC ? "public" : "random", (long long) ((esp_timer_get_time() - t0) / 1000));
}

}  // namespace ble_radio
