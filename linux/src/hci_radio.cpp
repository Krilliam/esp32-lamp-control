// Radio BLE via socket HCI "user channel" (Linux >= 3.14). Richiede CAP_NET_ADMIN (il servizio gira
// come root) e che bluetoothd non stia usando il controller (lo script di installazione lo disattiva).
//
// Comandi HCI usati (Bluetooth Core 4.x, vol. 2 parte E):
//   0x0C03 Reset · 0x0C01 Set Event Mask · 0x2001 LE Set Event Mask · 0x1009 Read BD_ADDR
//   0x2005 LE Set Random Address · 0x200B/0x200C LE Set Scan Parameters/Enable
//   0x2006 LE Set Advertising Parameters · 0x2008 LE Set Advertising Data · 0x200A LE Set Advertise Enable
//   0xFC01 Write_BD_ADDR (vendor Broadcom/Cypress: chip di Raspberry Pi e AP6212 del Banana Pi)
#include "hci_radio.h"

#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <random>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include "esp_log.h"

static const char *TAG = "radio";

// Costanti BlueZ (definite qui per non dipendere da libbluetooth-dev)
#ifndef AF_BLUETOOTH
#define AF_BLUETOOTH 31
#endif
static constexpr int BTPROTO_HCI = 1;
static constexpr unsigned short HCI_CHANNEL_USER = 1;
#define HCIDEVDOWN _IOW('H', 202, int)
struct sockaddr_hci {
  sa_family_t hci_family;
  unsigned short hci_dev;
  unsigned short hci_channel;
};

namespace lh {

static inline hub::BdAddr from_hci(const uint8_t *v) {
  hub::BdAddr a;
  for (int i = 0; i < 6; ++i) a.b[i] = v[5 - i];
  return a;
}
static inline void to_hci(const hub::BdAddr &a, uint8_t *out) {
  for (int i = 0; i < 6; ++i) out[i] = a.b[5 - i];
}

int64_t HciRadio::now_ms() const {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

HciRadio::~HciRadio() {
  running_ = false;
  tx_cv_.notify_all();
  if (rx_thread_.joinable()) rx_thread_.join();
  if (tx_thread_.joinable()) tx_thread_.join();
  if (fd_ >= 0) close(fd_);
}

bool HciRadio::begin(int dev, const ScanParams &sp, const std::string &public_mac) {
  scan_ = sp;
  ESP_LOGI(TAG, "scansione: ascolto %u ms ogni %u ms (%u%% del tempo), modalità %s", sp.window_ms, sp.interval_ms,
           sp.interval_ms ? sp.window_ms * 100 / sp.interval_ms : 0, sp.filter_dup ? "leggera" : "completa");
  fd_ = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, BTPROTO_HCI);
  if (fd_ < 0) {
    ESP_LOGE(TAG, "socket HCI non disponibile (%s): il kernel ha il Bluetooth?", strerror(errno));
    return false;
  }
  ioctl(fd_, HCIDEVDOWN, dev);  // il canale esclusivo richiede l'interfaccia "down"
  sockaddr_hci a = {};
  a.hci_family = AF_BLUETOOTH;
  a.hci_dev = (unsigned short) dev;
  a.hci_channel = HCI_CHANNEL_USER;
  if (bind(fd_, (sockaddr *) &a, sizeof(a)) < 0) {
    ESP_LOGE(TAG, "accesso esclusivo a hci%d fallito: %s. Servono i permessi di root e bluetoothd fermo "
                  "(sudo systemctl disable --now bluetooth)", dev, strerror(errno));
    close(fd_);
    fd_ = -1;
    return false;
  }
  running_ = true;
  rx_thread_ = std::thread(&HciRadio::rx_loop, this);

  if (cmd(0x0C03, {}) != 0) {
    ESP_LOGE(TAG, "HCI reset fallito: il controller non risponde");
    return false;
  }
  cmd(0x0C01, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x1F, 0x00, 0x20});  // eventi base + LE Meta (bit 61)
  cmd(0x2001, {0x1F, 0, 0, 0, 0, 0, 0, 0});
  if (!public_mac.empty()) {
    hub::BdAddr m;
    if (hub::BdAddr::parse(public_mac, m)) {
      std::vector<uint8_t> p(6);
      to_hci(m, p.data());
      int st = cmd(0xFC01, p);
      ESP_LOGW(TAG, "MAC Bluetooth pubblico forzato a %s: %s", m.str().c_str(),
               st == 0 ? "ok" : "rifiutato dal controller (comando vendor non supportato?)");
    }
  }
  std::vector<uint8_t> r;
  if (cmd(0x1009, {}, &r) == 0 && r.size() >= 7) public_addr_ = from_hci(&r[1]);

  // indirizzo random statico "nostro": 2 bit alti = 11
  std::random_device rd;
  for (auto &b : own_static_) b = (uint8_t) rd();
  own_static_[5] |= 0xC0;
  std::vector<uint8_t> ra(own_static_, own_static_ + 6);
  cmd(0x2005, ra);
  memcpy(ctrl_random_, own_static_, 6);

  ready_ = true;
  ESP_LOGI(TAG, "BLE pronto su hci%d. Indirizzo pubblico %s, random statico %s", dev, public_addr_.str().c_str(),
           from_hci(own_static_).str().c_str());
  tx_thread_ = std::thread(&HciRadio::tx_loop, this);
  start_scan();
  return true;
}

// Invia un comando e attende Command Complete / Command Status. Ritorna lo status HCI (0 = ok), -1 timeout.
int HciRadio::cmd(uint16_t opcode, const std::vector<uint8_t> &params, std::vector<uint8_t> *ret, int timeout_ms) {
  std::lock_guard<std::mutex> one(cmd_mtx_);
  std::vector<uint8_t> pkt = {0x01, (uint8_t) (opcode & 0xFF), (uint8_t) (opcode >> 8), (uint8_t) params.size()};
  pkt.insert(pkt.end(), params.begin(), params.end());
  {
    std::lock_guard<std::mutex> l(resp_mtx_);
    wait_opcode_ = opcode;
    resp_ready_ = false;
  }
  if (write(fd_, pkt.data(), pkt.size()) != (ssize_t) pkt.size()) {
    ESP_LOGE(TAG, "scrittura comando 0x%04X fallita: %s", opcode, strerror(errno));
    return -1;
  }
  std::unique_lock<std::mutex> l(resp_mtx_);
  if (!resp_cv_.wait_for(l, std::chrono::milliseconds(timeout_ms), [&] { return resp_ready_; })) {
    ESP_LOGE(TAG, "timeout del comando HCI 0x%04X", opcode);
    wait_opcode_ = 0;
    return -1;
  }
  wait_opcode_ = 0;
  if (ret) *ret = resp_;
  return resp_.empty() ? 0 : resp_[0];
}

void HciRadio::rx_loop() {
  uint8_t buf[300];
  while (running_) {
    pollfd p = {fd_, POLLIN, 0};
    if (poll(&p, 1, 200) <= 0) continue;
    ssize_t n = read(fd_, buf, sizeof(buf));
    if (n <= 0) {
      if (errno == EINTR || errno == EAGAIN) continue;
      ESP_LOGE(TAG, "lettura HCI fallita: %s", strerror(errno));
      ready_ = false;
      break;
    }
    if (buf[0] == 0x04 && n >= 3) on_event(buf + 1, (size_t) n - 1);
  }
}

void HciRadio::on_event(const uint8_t *p, size_t len) {
  uint8_t evt = p[0], plen = p[1];
  const uint8_t *d = p + 2;
  if (plen + 2u > len) return;
  if (evt == 0x0E && plen >= 3) {  // Command Complete: ncmd, opcode, parametri di ritorno
    uint16_t op = (uint16_t) (d[1] | (d[2] << 8));
    std::lock_guard<std::mutex> l(resp_mtx_);
    if (op == wait_opcode_) {
      resp_.assign(d + 3, d + plen);
      resp_ready_ = true;
      resp_cv_.notify_all();
    }
  } else if (evt == 0x0F && plen >= 4) {  // Command Status: status, ncmd, opcode
    uint16_t op = (uint16_t) (d[2] | (d[3] << 8));
    std::lock_guard<std::mutex> l(resp_mtx_);
    if (op == wait_opcode_) {
      resp_.assign(d, d + 1);
      resp_ready_ = true;
      resp_cv_.notify_all();
    }
  } else if (evt == 0x3E && plen >= 2 && d[0] == 0x02) {  // LE Advertising Report
    uint8_t num = d[1];
    size_t off = 2;
    for (int i = 0; i < num; ++i) {
      if (off + 9 > plen) break;
      hub::AdvPacket pk;
      pk.evt_type = d[off];
      pk.addr_type = (d[off + 1] == 0 || d[off + 1] == 2) ? hub::AddrType::Public : hub::AddrType::Random;
      pk.addr = from_hci(d + off + 2);
      uint8_t dl = d[off + 8];
      if (off + 9 + dl + 1 > plen) break;
      pk.len = dl > 31 ? 31 : dl;
      memcpy(pk.data, d + off + 9, pk.len);
      pk.rssi = (int8_t) d[off + 9 + dl];
      pk.t_ms = now_ms();
      off += 10 + dl;
      reports_++;
      std::lock_guard<std::mutex> l(q_mtx_);
      if (rx_q_.size() >= 200) {
        rx_q_.pop_front();
        dropped_++;
      }
      rx_q_.push_back(pk);
      q_cv_.notify_one();
    }
  }
}

bool HciRadio::receive(hub::AdvPacket &out, int timeout_ms) {
  std::unique_lock<std::mutex> l(q_mtx_);
  if (!q_cv_.wait_for(l, std::chrono::milliseconds(timeout_ms), [&] { return !rx_q_.empty(); })) return false;
  out = rx_q_.front();
  rx_q_.pop_front();
  return true;
}

ScanParams HciRadio::scan_params() {
  std::lock_guard<std::mutex> l(scan_mtx_);
  return scan_;
}

bool HciRadio::start_scan() {
  ScanParams sp = scan_params();
  uint16_t itvl = (uint16_t) (sp.interval_ms * 1000 / 625), win = (uint16_t) (sp.window_ms * 1000 / 625);
  if (win > itvl) win = itvl;
  cmd(0x200C, {0x00, 0x00});
  // passiva, intervallo, finestra, indirizzo proprio pubblico, nessun filtro
  int st = cmd(0x200B, {0x00, (uint8_t) itvl, (uint8_t) (itvl >> 8), (uint8_t) win, (uint8_t) (win >> 8), 0x00, 0x00});
  // Modalità leggera: il controller scarta i pacchetti identici già visti (molto meno traffico sulla linea
  // interna chip<->sistema, condivisa con il Wi-Fi sul Pi). Il filtro viene azzerato ogni secondo da tx_loop.
  if (st == 0) st = cmd(0x200C, {0x01, (uint8_t) (sp.filter_dup ? 0x01 : 0x00)});
  if (st != 0) {
    ESP_LOGE(TAG, "avvio scansione fallito (status 0x%02X)", st);
    return false;
  }
  ESP_LOGD(TAG, "scansione passiva avviata (intervallo %u ms, finestra %u ms, %s)", sp.interval_ms, sp.window_ms,
           sp.filter_dup ? "leggera" : "completa");
  return true;
}

void HciRadio::stop_scan() { cmd(0x200C, {0x00, 0x00}); }

void HciRadio::set_scan_params(const ScanParams &sp) {
  {
    std::lock_guard<std::mutex> l(scan_mtx_);
    scan_ = sp;
  }
  ESP_LOGI(TAG, "scansione: ascolto %u ms ogni %u ms (%u%% del tempo), modalità %s", sp.window_ms, sp.interval_ms,
           sp.interval_ms ? sp.window_ms * 100 / sp.interval_ms : 0, sp.filter_dup ? "leggera" : "completa");
  if (ready_ && !busy_) start_scan();
}

// ---------------------------------------------------------------- trasmissione

hub::TxResult HciRadio::transmit(const hub::TxPlan &plan, std::string *err) {
  if (!ready_) {
    if (err) *err = "radio BLE non pronta";
    return hub::TxResult::Error;
  }
  if (plan.frames.empty()) {
    if (err) *err = "nessun frame da trasmettere";
    return hub::TxResult::Error;
  }
  for (auto &f : plan.frames)
    if (f.adv.size() > 31) {
      if (err) *err = "frame più lungo di 31 byte";
      return hub::TxResult::Error;
    }
  if (plan.addr_mode == hub::TxAddrMode::Custom && plan.addr_type == hub::AddrType::Public && plan.addr != public_addr_) {
    if (err)
      *err = "il telecomando usa un indirizzo PUBBLICO (" + plan.addr.str() +
             "): impostalo come MAC Bluetooth nelle impostazioni e riavvia il servizio";
    return hub::TxResult::Error;
  }
  bool expected = false;
  if (!busy_.compare_exchange_strong(expected, true)) return hub::TxResult::Busy;
  {
    std::lock_guard<std::mutex> l(tx_mtx_);
    tx_q_.push_back(plan);
  }
  tx_cv_.notify_one();
  return hub::TxResult::Queued;
}

void HciRadio::tx_loop() {
  while (running_) {
    hub::TxPlan plan;
    {
      std::unique_lock<std::mutex> l(tx_mtx_);
      bool woke = tx_cv_.wait_for(l, std::chrono::milliseconds(kDupResetMs), [&] { return !tx_q_.empty() || !running_; });
      if (!running_) return;
      if (!woke) {
        // nessuna trasmissione: in modalità leggera riavvia la scansione per azzerare il filtro duplicati,
        // così la prossima pressione di un tasto (anche con dati identici alla precedente) viene vista.
        l.unlock();
        if (ready_ && !busy_ && scan_params().filter_dup) {
          cmd(0x200C, {0x00, 0x00});
          cmd(0x200C, {0x01, 0x01});
        }
        continue;
      }
      plan = tx_q_.front();
      tx_q_.pop_front();
    }
    run_plan(plan);
    busy_ = false;
  }
}

void HciRadio::run_plan(const hub::TxPlan &plan) {
  int64_t t0 = now_ms();
  stop_scan();
  uint8_t own_type = 0x01;  // random
  if (plan.addr_mode == hub::TxAddrMode::Custom && plan.addr_type == hub::AddrType::Public) {
    own_type = 0x00;
  } else {
    uint8_t want[6];
    if (plan.addr_mode == hub::TxAddrMode::Custom)
      to_hci(plan.addr, want);
    else
      memcpy(want, own_static_, 6);
    if (memcmp(want, ctrl_random_, 6) != 0) {
      int st = cmd(0x2005, std::vector<uint8_t>(want, want + 6));
      if (st != 0) {
        ESP_LOGE(TAG, "LE_Set_Random_Address %s rifiutato (status 0x%02X)", from_hci(want).str().c_str(), st);
        start_scan();
        return;
      }
      memcpy(ctrl_random_, want, 6);
      ESP_LOGI(TAG, "indirizzo random del controller = %s (%s)", from_hci(want).str().c_str(),
               from_hci(want).random_kind());
    }
  }
  uint16_t req_ms = plan.interval_ms < 20 ? 20 : plan.interval_ms;
  int sent = 0;
  for (int r = 0; r < (plan.repeats ? plan.repeats : 1); ++r) {
    for (auto &f : plan.frames) {
      uint16_t itvl = (uint16_t) ((uint32_t) (min_itvl_100_ && req_ms < 100 ? 100 : req_ms) * 1000 / 625);
      std::vector<uint8_t> ap = {(uint8_t) itvl, (uint8_t) (itvl >> 8), (uint8_t) itvl, (uint8_t) (itvl >> 8),
                                 0x03 /* ADV_NONCONN_IND */, own_type, 0x00, 0, 0, 0, 0, 0, 0, 0x07, 0x00};
      int st = cmd(0x2006, ap);
      if (st == 0x12 && !min_itvl_100_) {
        // Alcuni controller applicano il minimo di 100 ms della specifica 4.x per i pacchetti non connettibili
        min_itvl_100_ = true;
        ESP_LOGW(TAG, "il controller rifiuta intervalli < 100 ms per ADV_NONCONN_IND: uso 100 ms");
        itvl = 0xA0;
        ap[0] = ap[2] = (uint8_t) itvl;
        ap[1] = ap[3] = (uint8_t) (itvl >> 8);
        st = cmd(0x2006, ap);
      }
      if (st != 0) {
        ESP_LOGE(TAG, "LE_Set_Advertising_Parameters status 0x%02X", st);
        continue;
      }
      std::vector<uint8_t> data(32, 0);
      data[0] = (uint8_t) f.adv.size();
      memcpy(&data[1], f.adv.data(), f.adv.size());
      cmd(0x2008, data);
      if (cmd(0x200A, {0x01}) != 0) {
        ESP_LOGE(TAG, "avvio advertising fallito");
        continue;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(f.duration_ms ? f.duration_ms : 100));
      cmd(0x200A, {0x00});
      sent++;
    }
    if (plan.gap_ms && r + 1 < plan.repeats) std::this_thread::sleep_for(std::chrono::milliseconds(plan.gap_ms));
  }
  start_scan();
  ESP_LOGI(TAG, "TX '%s': %d frame, %d ripetizioni, intervallo %u ms, da %s (%s) in %lld ms", plan.label.c_str(), sent,
           plan.repeats, min_itvl_100_ && req_ms < 100 ? 100 : req_ms,
           plan.addr_mode == hub::TxAddrMode::Custom ? plan.addr.str().c_str() : "indirizzo proprio",
           own_type == 0 ? "public" : "random", (long long) (now_ms() - t0));
}

}  // namespace lh
