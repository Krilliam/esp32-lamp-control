#pragma once
// Logica applicativa dell'hub telecomandi: indipendente dall'hardware.
// Riceve i pacchetti dalla radio (process_adv), mantiene l'elenco dei rilevati,
// e (dalle fasi successive) telecomandi salvati, apprendimento, trasmissione.
#include <functional>
#include <mutex>
#include <string>
#include "hub/detector.h"
#include "hub/radio.h"

namespace hub {

using Clock = std::function<int64_t()>;  // ms dall'avvio

class Hub {
 public:
  Hub(IRadio &radio, Clock clock) : radio_(radio), clock_(std::move(clock)) {}

  // Chiamata dal task che svuota la coda della radio (mai dal callback BLE).
  void process_adv(const AdvPacket &p);
  // Da chiamare periodicamente (~100 ms): timeout apprendimento, salvataggi differiti.
  void tick();

  std::string detected_json(bool all);
  void clear_detected();

  int64_t now() const { return clock_(); }

 private:
  IRadio &radio_;
  Clock clock_;
  std::recursive_mutex mtx_;
  Detector detector_;
  uint32_t adv_count_ = 0;
};

}  // namespace hub
