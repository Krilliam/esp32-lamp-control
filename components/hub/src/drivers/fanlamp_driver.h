#pragma once
#include "hub/driver.h"

namespace hub {

// Protocollo "fanlamp": FanLamp Pro / LampSmart Pro (codec portati da ha-ble-adv, vedi protocols/fanlamp.h).
// Il pulsante è un COMANDO (cmd/param/args), non un pacchetto: a ogni pressione il pacchetto viene
// ricodificato con contatore e seed nuovi, come fa l'app.
class FanlampDriver : public ProtocolDriver {
 public:
  const char *name() const override { return "fanlamp"; }
  bool recognise(const AdvPacket &p, Recognition &out) override;
  bool belongs(const Remote &r, const AdvPacket &p, const Recognition &rec) override;
  int identify_button(const Remote &r, const AdvPacket &p, const Recognition &rec) override;
  void init_remote(Remote &r, const AdvPacket &p, const Recognition &rec) override;
  bool learn(const Remote &r, const Capture &c, Button &b, std::string &err) override;
  bool build(Remote &r, Button &b, TxPlan &plan, std::string &err) override;
  TxParams default_tx() const override;

  // Telecomando "virtuale" (l'ESP32 si abbina come nuovo telecomando dell'app)
  static bool make_virtual(Remote &r, const std::string &variant, uint8_t index, std::string &err);
  // Pulsanti predefiniti (Abbina, on, off, ...) adatti al codec del telecomando
  static std::vector<Button> presets(const Remote &r);
};

}  // namespace hub
