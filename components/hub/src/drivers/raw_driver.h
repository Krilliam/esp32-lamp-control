#pragma once
#include "hub/driver.h"

namespace hub {

// Protocollo "raw": apprendi e ripeti l'advertising così com'è, clonando l'indirizzo sorgente.
class RawDriver : public ProtocolDriver {
 public:
  const char *name() const override { return "raw"; }
  bool recognise(const AdvPacket &p, Recognition &out) override;
  bool belongs(const Remote &r, const AdvPacket &p, const Recognition &rec) override;
  int identify_button(const Remote &r, const AdvPacket &p, const Recognition &rec) override;
  void init_remote(Remote &r, const AdvPacket &p, const Recognition &rec) override;
  bool learn(const Remote &r, const Capture &c, Button &b, std::string &err) override;
  bool build(Remote &r, Button &b, TxPlan &plan, std::string &err) override;
  TxParams default_tx() const override;
  static std::string id_of(const AdvPacket &p);
};

}  // namespace hub
