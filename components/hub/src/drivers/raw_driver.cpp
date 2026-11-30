#include "raw_driver.h"
#include "protocols/adv.h"

namespace hub {

// Byte iniziali del manufacturer data usati come ID del telecomando. Il GM-2.4G trasmette sempre
// dallo stesso indirizzo (73:70:65:65:64:6D) e i primi 5 byte del payload identificano il telecomando.
static constexpr int RAW_ID_LEN = 5;

std::string RawDriver::id_of(const AdvPacket &p) {
  auto s = proto::summarize_ad(p.data, p.len);
  if (!s.has_mfr || s.mfr_payload_len < RAW_ID_LEN + 1) return "";
  return proto::to_hex(s.mfr_payload, RAW_ID_LEN);
}

TxParams RawDriver::default_tx() const {
  TxParams t;
  t.duration = 400;  // il GM-2.4G trasmette per qualche centinaio di ms
  t.interval = 20;   // minimo consentito dal controller BLE 4.2 per ADV_NONCONN_IND
  t.repeats = 1;
  t.gap = 100;
  t.strategy = "exact";
  return t;
}

bool RawDriver::recognise(const AdvPacket &p, Recognition &out) {
  // Accettiamo advertising non connettibili/scannable con dati: il filtro "probabile
  // telecomando" (manufacturer data) è applicato nella visualizzazione.
  if (p.len == 0) return false;
  if (p.evt_type != ADV_NONCONN_IND && p.evt_type != ADV_SCAN_IND) return false;
  out.protocol = "raw";
  out.raw_id = id_of(p);
  out.key = "raw:" + p.addr.str() + (out.raw_id.empty() ? "" : ":" + out.raw_id);
  if (!out.raw_id.empty()) out.summary = "ID telecomando " + out.raw_id;
  return true;
}

bool RawDriver::belongs(const Remote &r, const AdvPacket &p, const Recognition &rec) {
  if (rec.protocol != "raw" || !r.has_addr || r.addr != p.addr) return false;
  if (!r.raw_id.empty() && rec.raw_id != r.raw_id) return false;
  if (r.has_company) {
    auto s = proto::summarize_ad(p.data, p.len);
    if (!s.has_mfr || s.company != r.company) return false;
  }
  return true;
}

int RawDriver::identify_button(const Remote &r, const AdvPacket &p, const Recognition &) {
  // 1) corrispondenza esatta con uno dei frame salvati
  for (auto &b : r.buttons)
    for (auto &f : b.frames)
      if (f.size() == p.len && memcmp(f.data(), p.data, p.len) == 0) return b.id;
  // 2) un solo pulsante che differisce di un solo byte (es. contatore)
  int found = 0, count = 0;
  for (auto &b : r.buttons) {
    if (b.frames.empty() || b.frames[0].size() != p.len) continue;
    int diff = 0;
    for (size_t i = 0; i < p.len; ++i)
      if (b.frames[0][i] != p.data[i]) diff++;
    if (diff == 1) {
      found = b.id;
      count++;
    }
  }
  return count == 1 ? found : 0;
}

void RawDriver::init_remote(Remote &r, const AdvPacket &p, const Recognition &rec) {
  r.protocol = "raw";
  r.has_addr = true;
  r.addr = p.addr;
  r.addr_type = p.addr_type;
  r.clone_addr = true;
  auto s = proto::summarize_ad(p.data, p.len);
  r.has_company = s.has_mfr;
  r.company = s.company;
  r.raw_id = rec.raw_id;
}

bool RawDriver::learn(const Remote &r, const Capture &c, Button &b, std::string &err) {
  if (c.frames.empty()) {
    err = "nessun pacchetto catturato";
    return false;
  }
  b.frames.clear();
  for (auto &f : c.frames) b.frames.emplace_back(f.data, f.data + f.len);
  b.has_cmd = false;
  // Durata della raffica originale (arrotondata), se plausibile
  int dur = (int) (c.last_ms - c.first_ms) + 40;
  if (c.packets >= 3 && dur >= 100) {
    if (dur > 2000) dur = 2000;
    b.tx.duration = (uint16_t) dur;
  }
  return true;
}

bool RawDriver::build(Remote &r, Button &b, TxPlan &plan, std::string &err) {
  if (b.frames.empty()) {
    err = "il pulsante non ha un pacchetto appreso";
    return false;
  }
  TxParams t = b.tx;
  t.merge_from(r.tx);
  t.merge_from(default_tx());
  plan.interval_ms = t.interval;
  plan.repeats = t.repeats;
  plan.gap_ms = t.gap;
  if (r.clone_addr && r.has_addr) {
    plan.addr_mode = TxAddrMode::Custom;
    plan.addr = r.addr;
    plan.addr_type = r.addr_type;
  } else {
    plan.addr_mode = TxAddrMode::Own;
  }
  uint16_t per_frame = (uint16_t) (t.duration / b.frames.size());
  if (per_frame < 30) per_frame = 30;
  for (auto &f : b.frames) {
    TxFrame tf;
    tf.adv = f;
    tf.duration_ms = per_frame;
    plan.frames.push_back(tf);
  }
  if (t.strategy == "increment" && t.inc_index >= 0) {
    // Replay con un byte incrementato a ogni pressione (ipotesi "contatore anti-duplicato")
    auto &f0 = plan.frames[0].adv;
    if ((size_t) t.inc_index >= f0.size()) {
      err = "inc_index oltre la lunghezza del pacchetto";
      return false;
    }
    b.inc_counter++;
    for (auto &f : plan.frames)
      if ((size_t) t.inc_index < f.adv.size()) f.adv[t.inc_index] = (uint8_t) (f.adv[t.inc_index] + b.inc_counter);
  }
  return true;
}

}  // namespace hub
