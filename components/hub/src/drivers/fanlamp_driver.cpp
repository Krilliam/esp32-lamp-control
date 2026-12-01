#include "fanlamp_driver.h"
#include <cstdio>
#include "hub/random.h"
#include "protocols/fanlamp.h"

namespace hub {

namespace fl = proto::fanlamp;

static const fl::Codec *codec_of(const std::string &variant, const fl::Variant **var) {
  *var = fl::find_variant(variant);
  return *var ? fl::find_codec((*var)->codec_id) : fl::find_codec(variant);
}

TxParams FanlampDriver::default_tx() const {
  // py: BleAdvCodec.duration = 750, interval = 30 (ha-ble-adv models.py)
  TxParams t;
  t.duration = 750;
  t.interval = 30;
  t.repeats = 1;
  t.gap = 100;
  return t;
}

bool FanlampDriver::recognise(const AdvPacket &p, Recognition &out) {
  fl::Cmd cmd;
  fl::Config cfg;
  const fl::Codec *c = fl::decode_adv(p.data, p.len, cmd, cfg);
  if (!c) return false;
  out.protocol = "fanlamp";
  out.codec = fl::variant_name(*c, cfg);
  out.fl_id = cfg.id;
  out.fl_index = cfg.index;
  out.fl_tx_count = cfg.tx_count;
  out.fl_seed = cfg.seed;
  out.cmd.cmd = cmd.cmd;
  out.cmd.param = cmd.param;
  memcpy(out.cmd.args, cmd.args, 4);
  char key[96];
  snprintf(key, sizeof(key), "fanlamp:%s:%08lX:%u", out.codec.c_str(), (unsigned long) cfg.id, cfg.index);
  out.key = key;
  out.summary = out.codec + " " + fl::describe(*c, cmd, cfg);
  return true;
}

bool FanlampDriver::belongs(const Remote &r, const AdvPacket &, const Recognition &rec) {
  return rec.protocol == "fanlamp" && rec.codec == r.codec && rec.fl_id == r.fl_id && rec.fl_index == r.fl_index;
}

int FanlampDriver::identify_button(const Remote &r, const AdvPacket &, const Recognition &rec) {
  for (auto &b : r.buttons)
    if (b.has_cmd && b.cmd == rec.cmd) return b.id;
  // stesso comando e parametro (es. luminosità con valori diversi): solo se univoco
  int found = 0, n = 0;
  for (auto &b : r.buttons)
    if (b.has_cmd && b.cmd.cmd == rec.cmd.cmd && b.cmd.param == rec.cmd.param) {
      found = b.id;
      n++;
    }
  return n == 1 ? found : 0;
}

void FanlampDriver::init_remote(Remote &r, const AdvPacket &p, const Recognition &rec) {
  r.protocol = "fanlamp";
  r.codec = rec.codec;
  r.fl_id = rec.fl_id;
  r.fl_index = rec.fl_index;
  r.fl_virtual = false;
  r.tx_count = rec.fl_tx_count;  // continuiamo la numerazione del telecomando originale
  r.has_addr = true;             // solo informativo: le lampade FanLamp non controllano l'indirizzo
  r.addr = p.addr;
  r.addr_type = p.addr_type;
  // le lampade FanLamp non controllano l'indirizzo; i telecomandi remote_v4 (GM-2.4G) hanno invece un
  // indirizzo fisso (73:70:65:65:64:6D) che la lampada potrebbe verificare: lo cloniamo
  r.clone_addr = rec.codec == "remote_v4";
}

bool FanlampDriver::learn(const Remote &r, const Capture &c, Button &b, std::string &err) {
  if (c.first.protocol != "fanlamp") {
    err = "il pacchetto ricevuto non è FanLamp";
    return false;
  }
  b.frames.clear();
  b.has_cmd = true;
  b.cmd = c.first.cmd;
  return true;
}

bool FanlampDriver::build(Remote &r, Button &b, TxPlan &plan, std::string &err) {
  if (!b.has_cmd) {
    err = "il pulsante non ha un comando FanLamp";
    return false;
  }
  const fl::Variant *var;
  const fl::Codec *c = codec_of(r.codec, &var);
  if (!c) {
    err = "codec FanLamp sconosciuto: " + r.codec;
    return false;
  }
  if (c->kind == fl::Kind::V2 && !var) {
    err = "variante V2 senza parametri: " + r.codec;
    return false;
  }
  fl::Config cfg;
  cfg.id = r.fl_id;
  cfg.index = r.fl_index;
  // py: encode_advs: tx_count = (tx_count + 1) % 125, seed casuale in [1, 0xFFF5]
  // remote_v4: i telecomandi reali contano fino a 255 (visto 0xAB, 0xF7), non fino a 125 come le app FanLamp
  r.tx_count = (uint8_t) ((r.tx_count + 1) % (c->kind == fl::Kind::RemoteV4 ? 256 : 125));
  cfg.tx_count = r.tx_count;
  uint16_t sm = fl::seed_max(*c);
  cfg.seed = sm ? (uint16_t) (1 + random32() % sm) : 0;
  if (var) {
    cfg.v2_sign = var->v2_sign;
    memcpy(cfg.v2_pfx, var->v2_pfx, 3);
  }
  fl::Cmd cmd;
  cmd.cmd = b.cmd.cmd;
  cmd.param = b.cmd.param;
  memcpy(cmd.args, b.cmd.args, 4);
  TxParams t = b.tx;
  t.merge_from(r.tx);
  t.merge_from(default_tx());
  if (c->kind == fl::Kind::RemoteV4) {
    // Il telecomando GM-2.4G manda DUE messaggi per ogni pressione (registrati con la diagnostica):
    //   1) arg0 = 0, comando,          contatore N     ("tasto premuto")
    //   2) arg0 = 1, comando | 0x40,   contatore N+1   ("tasto rilasciato")
    // e la lampada esegue il comando solo con la sequenza completa.
    uint8_t base = cmd.cmd & 0x3F;
    uint16_t half = (uint16_t) (t.duration / 2 < 100 ? 100 : t.duration / 2);
    for (int phase = 0; phase < 2; ++phase) {
      fl::Cmd pc = cmd;
      pc.cmd = base;
      pc.args[0] = (uint8_t) phase;
      pc.args[1] = phase ? 0x40 : 0x00;
      if (phase == 1) {
        r.tx_count = (uint8_t) (r.tx_count + 1);
        cfg.tx_count = r.tx_count;
      }
      TxFrame f;
      if (!fl::encode_adv(*c, pc, cfg, f.adv)) {
        err = "codifica remote_v4 fallita";
        return false;
      }
      f.duration_ms = half;
      plan.frames.push_back(f);
    }
  } else {
    TxFrame f;
    if (!fl::encode_adv(*c, cmd, cfg, f.adv)) {
      err = "codifica FanLamp fallita";
      return false;
    }
    f.duration_ms = t.duration;
    plan.frames.push_back(f);
  }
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
  return true;
}

bool FanlampDriver::make_virtual(Remote &r, const std::string &variant, uint8_t index, std::string &err) {
  const fl::Variant *var;
  const fl::Codec *c = codec_of(variant, &var);
  if (!c || !c->encodable) {
    err = "variante non utilizzabile in trasmissione: " + variant;
    return false;
  }
  r.protocol = "fanlamp";
  r.codec = var ? var->name : c->id;
  r.fl_virtual = true;
  r.fl_index = index;
  r.has_addr = false;
  r.clone_addr = false;
  uint32_t id = random32();
  if (c->kind == fl::Kind::V2) {
    r.fl_id = id ? id : 1;
  } else {
    // V1: id a 24 bit; i bit 8..11 sono occupati dall'indice (group_index & 0xF0FF)
    r.fl_id = id & 0x00FFF0FF;
    if (c->xor1) r.fl_id = (r.fl_id & 0xFFFF) | 0x010000;  // py: con xor1 il byte alto vale sempre 1
  }
  r.tx_count = (uint8_t) (random32() % 125);
  r.buttons = presets(r);
  return true;
}

std::vector<Button> FanlampDriver::presets(const Remote &r) {
  const fl::Variant *var;
  const fl::Codec *c = codec_of(r.codec, &var);
  bool v2 = c && c->kind == fl::Kind::V2;
  // Luce CCT (py: _get_cww_translators): V1 -> (param, arg0=freddo, arg1=caldo); V2 -> (arg0, arg1, arg2)
  auto cww = [&](const char *name, uint8_t mode, uint8_t cold, uint8_t warm) {
    Button b;
    b.name = name;
    b.has_cmd = true;
    b.cmd.cmd = 0x21;
    if (v2) {
      b.cmd.args[0] = mode;
      b.cmd.args[1] = cold;
      b.cmd.args[2] = warm;
    } else {
      b.cmd.param = mode;
      b.cmd.args[0] = cold;
      b.cmd.args[1] = warm;
    }
    return b;
  };
  auto simple = [](const char *name, uint8_t cmd) {
    Button b;
    b.name = name;
    b.has_cmd = true;
    b.cmd.cmd = cmd;
    return b;
  };
  std::vector<Button> v;
  if (c && c->kind == fl::Kind::RemoteV4) {
    // py: remotes.py TRANS (telecomando generico): niente abbinamento, passo = arg0
    auto step = [&](const char *name, uint8_t cmd) {
      Button b = simple(name, cmd);
      b.cmd.args[0] = 1;
      return b;
    };
    v.push_back(simple("on", 0x08));
    v.push_back(simple("off", 0x06));
    v.push_back(step("luminosità su", 0x0A));
    v.push_back(step("luminosità giù", 0x0B));
    v.push_back(step("più freddo", 0x02));
    v.push_back(step("più caldo", 0x03));
    v.push_back(simple("notte", 0x10));
    int id = 1;
    for (auto &b : v) b.id = id++;
    return v;
  }
  Button pair = simple("Abbina", 0x28);
  pair.tx.duration = 3000;  // la lampada ascolta l'abbinamento per pochi secondi dopo l'accensione
  v.push_back(pair);
  v.push_back(simple("on", 0x10));
  v.push_back(simple("off", 0x11));
  v.push_back(cww("luce piena", 0x00, 255, 255));
  v.push_back(cww("bianco freddo", 0x00, 255, 0));
  v.push_back(cww("bianco caldo", 0x00, 0, 255));
  v.push_back(cww("50%", 0x00, 127, 127));
  v.push_back(simple("notte", 0x23));
  Button unpair = simple("Dissocia", 0x45);
  unpair.tx.duration = 3000;
  v.push_back(unpair);
  int id = 1;
  for (auto &b : v) {
    b.id = id++;
    b.slug.clear();
  }
  return v;
}

}  // namespace hub
