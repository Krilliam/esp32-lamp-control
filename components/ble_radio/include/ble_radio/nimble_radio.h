#pragma once
#include <atomic>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "hub/radio.h"

namespace ble_radio {

struct ScanParams {
  uint16_t interval_ms = 50;
  uint16_t window_ms = 30;
};

class NimbleRadio : public hub::IRadio {
 public:
  // Da chiamare una sola volta, dopo nvs_flash_init().
  bool begin(const ScanParams &sp);

  hub::TxResult transmit(const hub::TxPlan &plan, std::string *err) override;
  bool busy() const override { return busy_.load(); }
  hub::BdAddr public_addr() const override { return public_addr_; }
  bool ready() const override { return synced_.load(); }

  // Pacchetti ricevuti (riempita dal callback di scansione, svuotata dal task dell'hub).
  bool receive(hub::AdvPacket &out, TickType_t wait) { return xQueueReceive(rx_q_, &out, wait) == pdTRUE; }
  uint32_t dropped() const { return dropped_.load(); }
  void set_scan_params(const ScanParams &sp);

  // Uso interno (callback C di NimBLE)
  void on_sync();
  void on_reset(int reason);
  void on_disc(const void *desc);
  void on_disc_complete();

 private:
  static void tx_task_entry(void *arg);
  void tx_task();
  bool start_scan();
  void stop_scan();
  bool apply_address(const hub::TxPlan &plan, uint8_t *own_addr_type, std::string *err);
  void run_plan(const hub::TxPlan &plan);

  QueueHandle_t rx_q_ = nullptr;
  QueueHandle_t tx_q_ = nullptr;
  std::atomic<bool> busy_{false};
  std::atomic<bool> synced_{false};
  std::atomic<bool> scanning_{false};
  std::atomic<bool> scan_paused_{false};
  std::atomic<uint32_t> dropped_{0};
  ScanParams scan_params_;
  hub::BdAddr public_addr_;
  uint8_t own_static_[6] = {0};   // indirizzo random statico dell'ESP (ordine NimBLE, LSB first)
  uint8_t ctrl_random_[6] = {0};  // indirizzo random attualmente impostato nel controller
};

}  // namespace ble_radio
