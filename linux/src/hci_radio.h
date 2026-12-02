#pragma once
// Backend radio per Linux: socket HCI in modalità "user channel" (accesso esclusivo al chip
// Bluetooth, BlueZ/bluetoothd non deve usarlo). È l'equivalente della VHCI dell'ESP32: possiamo
// impostare qualunque indirizzo random (anche 73:70:65:65:64:6D) e fare scansione passiva + advertising raw.
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "hub/radio.h"

namespace lh {

struct ScanParams {
  uint16_t interval_ms = 200;
  uint16_t window_ms = 30;
  bool filter_dup = true;  // filtro duplicati del controller, azzerato ogni kDupResetMs
};

class HciRadio : public hub::IRadio {
 public:
  ~HciRadio() override;
  // dev = indice hciN; public_mac (opzionale) = MAC pubblico da forzare (comando vendor Broadcom/Cypress)
  bool begin(int dev, const ScanParams &sp, const std::string &public_mac);

  hub::TxResult transmit(const hub::TxPlan &plan, std::string *err) override;
  bool busy() const override { return busy_.load(); }
  hub::BdAddr public_addr() const override { return public_addr_; }
  bool ready() const override { return ready_.load(); }

  bool receive(hub::AdvPacket &out, int timeout_ms);
  uint32_t dropped() const { return dropped_.load(); }
  uint32_t reports() const { return reports_.load(); }
  void set_scan_params(const ScanParams &sp);

 private:
  int cmd(uint16_t opcode, const std::vector<uint8_t> &params, std::vector<uint8_t> *ret = nullptr, int timeout_ms = 2000);
  void rx_loop();
  void tx_loop();
  void on_event(const uint8_t *p, size_t len);
  bool start_scan();
  void stop_scan();
  void run_plan(const hub::TxPlan &plan);
  int64_t now_ms() const;
  ScanParams scan_params();

  static constexpr int kDupResetMs = 1000;

  int fd_ = -1;
  std::atomic<bool> running_{false}, ready_{false}, busy_{false};
  std::atomic<uint32_t> dropped_{0};
  std::atomic<uint32_t> reports_{0};  // pacchetti ricevuti dal controller (per la diagnostica del carico)
  std::thread rx_thread_, tx_thread_;
  std::mutex scan_mtx_;
  ScanParams scan_;
  hub::BdAddr public_addr_;
  uint8_t own_static_[6] = {0};   // ordine HCI (LSB first)
  uint8_t ctrl_random_[6] = {0};
  bool min_itvl_100_ = false;  // il controller rifiuta intervalli < 100 ms per ADV_NONCONN_IND

  // comando in attesa di risposta
  std::mutex cmd_mtx_;
  std::mutex resp_mtx_;
  std::condition_variable resp_cv_;
  uint16_t wait_opcode_ = 0;
  bool resp_ready_ = false;
  std::vector<uint8_t> resp_;

  // code
  std::mutex q_mtx_;
  std::condition_variable q_cv_;
  std::deque<hub::AdvPacket> rx_q_;
  std::mutex tx_mtx_;
  std::condition_variable tx_cv_;
  std::deque<hub::TxPlan> tx_q_;
};

}  // namespace lh
