// Porting di ha-ble-adv/custom_components/ble_adv/codecs/fanlamp.py (vedi fanlamp.h per i riferimenti).
// I commenti "py:" indicano la funzione Python corrispondente.
#include "protocols/fanlamp.h"
#include <cstdio>
#include <cstring>
#include "protocols/adv.h"
#include "protocols/aes128.h"

namespace proto {
namespace fanlamp {

// py: FanLampEncoderV1Base.PREFIX
static const uint8_t V1_PREFIX[8] = {0xAA, 0x98, 0x43, 0xAF, 0x0B, 0x46, 0x46, 0x46};

// py: FLCODECS + LSCODECS (stesso ordine)
//     id, kind, ble_type, ad_flag, header, hdr_len, arg2, arg2_only_on_pair, xor1, forced_crc2, device_type, encodable
static const Codec CODECS[] = {
    // FanLamp Pro app Android / iOS
    {"fanlamp_pro_v1", Kind::V1, 0x03, 0x19, {0x77, 0xF8}, 2, 0x83, false, false, -1, 0, true},
    {"fanlamp_pro_v2", Kind::V2, 0x03, 0x19, {0xF0, 0x08}, 2, 0, false, false, -1, 0x0400, true},
    // FanLamp telecomandi
    {"remote_v1", Kind::V1, 0xFF, -1, {0x56, 0x55, 0x18, 0x87, 0x52}, 5, 0x83, false, true, 0x9372, 0, true},
    {"fanlamp_pro_v1/r0", Kind::V1R0, 0xFF, 0x19, {0xF0, 0xFF}, 2, 0, false, false, -1, 0, false},
    {"fanlamp_pro_v1/r1", Kind::V1R1, 0xFF, 0x00, {0xF0, 0xFF}, 2, 0, false, false, 0x0000, 0, false},
    {"fanlamp_pro_v1/r3", Kind::V1, 0xFF, -1, {0x55, 0x55, 0x18, 0x87, 0x52}, 5, 0x83, false, true, 0x9372, 0, true},
    {"fanlamp_pro_v2/r", Kind::V2, 0x16, 0x02, {0xF0, 0x08}, 2, 0, false, false, -1, 0x0400, true},
    // LampSmart Pro app Android / iOS
    {"lampsmart_pro_v1", Kind::V1, 0x03, 0x19, {0x77, 0xF8}, 2, 0x81, true, false, -1, 0, true},
    {"lampsmart_pro_vi1", Kind::V1aa, 0x03, 0x19, {0xF9, 0x08}, 2, 0x81, true, false, -1, 0, true},
    {"lampsmart_pro_v2", Kind::V2, 0x03, 0x19, {0xF0, 0x08}, 2, 0, false, false, -1, 0x0100, true},
    // LampSmart telecomandi
    {"lampsmart_pro_v1/r1", Kind::V1, 0xFF, -1, {0x62, 0x55, 0x18, 0x87, 0x52}, 5, 0x00, false, true, 0x9372, 0, true},
    {"other_v1b", Kind::V1aa, 0x16, 0x02, {0xF9, 0x08}, 2, 0x81, true, true, -1, 0, true},
    {"other_v1a", Kind::V1, 0x03, 0x02, {0x77, 0xF8}, 2, 0x81, true, true, -1, 0, true},
    {"lampsmart_pro_v2/r", Kind::V2, 0x16, 0x02, {0xF0, 0x08}, 2, 0, false, false, -1, 0x0100, true},
    // Telecomandi fisici generici (py: remotes.py CODECS): header F0 FF, flags 0x1A, manufacturer data
    {"remote_v4", Kind::RemoteV4, 0xFF, 0x1A, {0xF0, 0xFF}, 2, 0, false, false, -1, 0, true},
};

// py: codecs/__init__.py DYN_CODEC_PARAM_MAP (+ i codec V1 con il loro nome)
static const Variant VARIANTS[] = {
    {"fanlamp_pro_v3", "fanlamp_pro_v2", true, {0x20, 0x80, 0x00}, "FanLamp Pro v3 (app, consigliato)"},
    {"fanlamp_pro_v2", "fanlamp_pro_v2", false, {0x10, 0x80, 0x00}, "FanLamp Pro v2 (app)"},
    {"fanlamp_pro_v1", "fanlamp_pro_v1", false, {0}, "FanLamp Pro v1 (app)"},
    {"fanlamp_pro_v3/se", "fanlamp_pro_v2", true, {0x10, 0x80, 0x00}, "Smart Elfin (v3)"},
    {"fanlamp_pro_v3/s1", "fanlamp_pro_v2", true, {0x20, 0x81, 0x00}, "FanLamp Pro v3 / s1"},
    {"fanlamp_pro_v3/s2", "fanlamp_pro_v2", true, {0x20, 0x82, 0x00}, "FanLamp Pro v3 / s2"},
    {"fanlamp_pro_v3/s3", "fanlamp_pro_v2", true, {0x20, 0x83, 0x00}, "FanLamp Pro v3 / s3"},
    {"fanlamp_pro_vi3", "fanlamp_pro_v2", true, {0x30, 0x80, 0x00}, "FanLamp Pro vi3"},
    {"fanlamp_pro_vi3/s1", "fanlamp_pro_v2", true, {0x30, 0x81, 0x00}, "FanLamp Pro vi3 / s1"},
    {"fanlamp_pro_vi3/s2", "fanlamp_pro_v2", true, {0x30, 0x82, 0x00}, "FanLamp Pro vi3 / s2"},
    {"fanlamp_pro_vi3/s3", "fanlamp_pro_v2", true, {0x30, 0x83, 0x00}, "FanLamp Pro vi3 / s3"},
    {"fanlamp_pro_v3/r3", "fanlamp_pro_v2/r", true, {0x10, 0x00, 0x55}, "telecomando FanLamp v3/r3"},
    {"remote_v2", "fanlamp_pro_v2/r", false, {0x10, 0x00, 0x56}, "telecomando FanLamp v2"},
    {"remote_v3", "fanlamp_pro_v2/r", true, {0x10, 0x00, 0x56}, "telecomando FanLamp v3"},
    {"remote_v1", "remote_v1", false, {0}, "telecomando FanLamp v1"},
    {"fanlamp_pro_v1/r0", "fanlamp_pro_v1/r0", false, {0}, "telecomando FanLamp v1/r0"},
    {"fanlamp_pro_v1/r1", "fanlamp_pro_v1/r1", false, {0}, "telecomando FanLamp v1/r1"},
    {"fanlamp_pro_v1/r3", "fanlamp_pro_v1/r3", false, {0}, "telecomando FanLamp v1/r3"},
    {"lampsmart_pro_v3", "lampsmart_pro_v2", true, {0x30, 0x80, 0x00}, "LampSmart Pro v3 (app)"},
    {"lampsmart_pro_v2", "lampsmart_pro_v2", false, {0x10, 0x80, 0x00}, "LampSmart Pro v2 (app)"},
    {"lampsmart_pro_v1", "lampsmart_pro_v1", false, {0}, "LampSmart Pro v1 (app)"},
    {"lampsmart_pro_vi1", "lampsmart_pro_vi1", false, {0}, "LampSmart Pro vi1 (app)"},
    {"lampsmart_pro_v3/s1", "lampsmart_pro_v2", true, {0x30, 0x81, 0x00}, "LampSmart Pro v3 / s1"},
    {"lampsmart_pro_v3/s2", "lampsmart_pro_v2", true, {0x30, 0x82, 0x00}, "LampSmart Pro v3 / s2"},
    {"lampsmart_pro_v3/s3", "lampsmart_pro_v2", true, {0x30, 0x83, 0x00}, "LampSmart Pro v3 / s3"},
    {"lampsmart_pro_v3/s0_1", "lampsmart_pro_v2", true, {0x20, 0x80, 0x00}, "LampSmart Pro v3 / s0_1"},
    {"lampsmart_pro_v3/s1_1", "lampsmart_pro_v2", true, {0x20, 0x81, 0x00}, "LampSmart Pro v3 / s1_1"},
    {"lampsmart_pro_v3/s2_1", "lampsmart_pro_v2", true, {0x20, 0x82, 0x00}, "LampSmart Pro v3 / s2_1"},
    {"lampsmart_pro_v3/s3_1", "lampsmart_pro_v2", true, {0x20, 0x83, 0x00}, "LampSmart Pro v3 / s3_1"},
    {"lampsmart_pro_vi3", "lampsmart_pro_v2", true, {0x21, 0x80, 0x00}, "LampSmart Pro vi3"},
    {"lampsmart_pro_vi3/s1", "lampsmart_pro_v2", true, {0x21, 0x81, 0x00}, "LampSmart Pro vi3 / s1"},
    {"lampsmart_pro_vi3/s2", "lampsmart_pro_v2", true, {0x21, 0x82, 0x00}, "LampSmart Pro vi3 / s2"},
    {"lampsmart_pro_vi3/s3", "lampsmart_pro_v2", true, {0x21, 0x83, 0x00}, "LampSmart Pro vi3 / s3"},
    {"remote_v21", "lampsmart_pro_v2/r", false, {0x10, 0x00, 0x56}, "telecomando LampSmart v2"},
    {"remote_v31", "lampsmart_pro_v2/r", true, {0x10, 0x00, 0x56}, "telecomando LampSmart v3"},
    {"other_v2", "lampsmart_pro_v2/r", false, {0x10, 0x80, 0x00}, "altro v2"},
    {"other_v3", "lampsmart_pro_v2/r", true, {0x10, 0x80, 0x00}, "altro v3"},
    {"lampsmart_pro_v2/r1", "lampsmart_pro_v2/r", false, {0x10, 0x00, 0x62}, "telecomando LampSmart v2/r1"},
    {"lampsmart_pro_v3/r1", "lampsmart_pro_v2/r", true, {0x10, 0x00, 0x62}, "telecomando LampSmart v3/r1"},
    {"lampsmart_pro_v1/r1", "lampsmart_pro_v1/r1", false, {0}, "telecomando LampSmart v1/r1"},
    {"other_v1a", "other_v1a", false, {0}, "altro v1a"},
    {"other_v1b", "other_v1b", false, {0}, "altro v1b"},
    {"remote_v4", "remote_v4", false, {0}, "telecomando generico v4 (es. GM-2.4G)"},
};

const Codec *codecs(size_t *count) {
  *count = sizeof(CODECS) / sizeof(CODECS[0]);
  return CODECS;
}

const Codec *find_codec(const std::string &id) {
  for (auto &c : CODECS)
    if (id == c.id) return &c;
  return nullptr;
}

const Variant *variants(size_t *count) {
  *count = sizeof(VARIANTS) / sizeof(VARIANTS[0]);
  return VARIANTS;
}

const Variant *find_variant(const std::string &name) {
  for (auto &v : VARIANTS)
    if (name == v.name) return &v;
  return nullptr;
}

std::string variant_name(const Codec &c, const Config &cfg) {
  for (auto &v : VARIANTS) {
    if (strcmp(v.codec_id, c.id) != 0) continue;
    if (c.kind != Kind::V2) return v.name;
    if (v.v2_sign == cfg.v2_sign && memcmp(v.v2_pfx, cfg.v2_pfx, 3) == 0) return v.name;
  }
  if (c.kind != Kind::V2) return c.id;
  char s[64];
  snprintf(s, sizeof(s), "%s/[%s,%02X%02X%02X]", c.id, cfg.v2_sign ? "sign" : "nosign", cfg.v2_pfx[0], cfg.v2_pfx[1],
           cfg.v2_pfx[2]);
  return s;
}

uint16_t seed_max(const Codec &c) {
  // py: FanLampEncoderV1._seed_max / FanLampEncoderV2._seed_max = 0xFFF5; V1R0/V1R1 non hanno seed
  // remote_v4: BleAdvCodec._seed_max = 0 (nessun seed)
  return (c.kind == Kind::V1R0 || c.kind == Kind::V1R1 || c.kind == Kind::RemoteV4) ? 0 : 0xFFF5;
}

// ------------------------------------------------------------------ primitive (py: utils.py)

void whiten(uint8_t *buf, size_t len, uint8_t seed, uint8_t xorer) {
  uint8_t r = seed;
  for (size_t i = 0; i < len; ++i) {
    uint8_t b = 0;
    for (int j = 0; j < 8; ++j) {
      r = (uint8_t) (r << 1);
      if (r & 0x80) {
        r ^= 0x11;
        b |= (uint8_t) (1 << j);
      }
      r &= 0x7F;
    }
    buf[i] ^= b ^ xorer;
  }
}

uint8_t reverse8(uint8_t x) {
  x = (uint8_t) (((x & 0x55) << 1) | ((x & 0xAA) >> 1));
  x = (uint8_t) (((x & 0x33) << 2) | ((x & 0xCC) >> 2));
  return (uint8_t) (((x & 0x0F) << 4) | ((x & 0xF0) >> 4));
}

static void reverse_all(uint8_t *buf, size_t len) {
  for (size_t i = 0; i < len; ++i) buf[i] = reverse8(buf[i]);
}

uint16_t crc16_ccitt(const uint8_t *buf, size_t len, uint16_t crc) {
  for (size_t i = 0; i < len; ++i) {
    crc ^= (uint16_t) (buf[i] << 8);
    for (int j = 0; j < 8; ++j) crc = (crc & 0x8000) ? (uint16_t) ((crc << 1) ^ 0x1021) : (uint16_t) (crc << 1);
  }
  return crc;
}

static inline uint16_t be16(const uint8_t *p) { return (uint16_t) ((p[0] << 8) | p[1]); }
static inline uint16_t le16(const uint8_t *p) { return (uint16_t) (p[0] | (p[1] << 8)); }
static inline void put_be16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t) (v >> 8);
  p[1] = (uint8_t) v;
}
static inline void put_le16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t) v;
  p[1] = (uint8_t) (v >> 8);
}

// ------------------------------------------------------------------ header e lunghezze

// py: FanLampEncoderV1Base.header(): header + whiten(reverse_all(PREFIX), 0x6F)
static size_t full_header(const Codec &c, uint8_t *out) {
  memcpy(out, c.hdr, c.hdr_len);
  size_t n = c.hdr_len;
  if (c.kind == Kind::V2 || c.kind == Kind::RemoteV4) return n;
  uint8_t pfx[9];
  size_t pl = 0;
  if (c.kind == Kind::V1aa) pfx[pl++] = 0x55;  // py: FanLampEncoderV1aa.PREFIX = [0x55] + PREFIX
  memcpy(pfx + pl, V1_PREFIX, 8);
  pl += 8;
  reverse_all(pfx, pl);
  whiten(pfx, pl, 0x6F);
  memcpy(out + n, pfx, pl);
  return n + pl;
}

// py: FanLampEncoder._len = 24, meno la lunghezza del PREFIX per i V1
static size_t data_len(const Codec &c) {
  switch (c.kind) {
    case Kind::RemoteV4: return 8;  // py: RemoteEncoder._len = 8
    case Kind::V2: return 24;
    case Kind::V1aa: return 15;
    default: return 16;
  }
}

// ------------------------------------------------------------------ V1 (py: FanLampEncoderV1Base / V1aa)

static uint16_t crc2(const Codec &c, const uint8_t *buf, size_t len) {
  // py: _crc2: forced_crc2 oppure crc16(buffer, 0xA5BE)  (0xA5BE = crc16([98 43 AF 0B 46], 0xFFFF))
  return c.forced_crc2 >= 0 ? (uint16_t) c.forced_crc2 : crc16_ccitt(buf, len, 0xA5BE);
}

// decrypt: buffer cifrato (16 o 15 byte) -> 14 byte in chiaro
static bool v1_decrypt(const Codec &c, const uint8_t *in, size_t len, uint8_t *dec) {
  uint8_t b[16];
  memcpy(b, in, len);
  if (c.kind == Kind::V1aa) {
    whiten(b, len, 0x2B);
    reverse_all(b, len);
    if (b[len - 1] != 0xAA) return false;
  } else {
    whiten(b, len, 0x0C);
    reverse_all(b, len);
    if (crc2(c, b, len - 2) != be16(b + len - 2)) return false;
  }
  memcpy(dec, b, 14);
  return true;
}

static size_t v1_encrypt(const Codec &c, const uint8_t *dec, uint8_t *out) {
  memcpy(out, dec, 14);
  size_t len;
  if (c.kind == Kind::V1aa) {
    out[14] = 0xAA;
    len = 15;
    reverse_all(out, len);
    whiten(out, len, 0x2B);
  } else {
    put_be16(out + 14, crc2(c, dec, 14));
    len = 16;
    reverse_all(out, len);
    whiten(out, len, 0x0C);
  }
  return len;
}

// py: FanLampEncoderV1._get_arg2
static uint8_t v1_get_arg2(const Codec &c, uint8_t cmd, uint8_t arg2) {
  if (cmd == 0x22) return arg2;
  if (cmd == 0x28 || (!c.arg2_only_on_pair && cmd != 0x12 && cmd != 0x13 && cmd != 0x1E && cmd != 0x1F)) return c.arg2;
  return 0;
}

static bool v1_to_enc(const Codec &c, const uint8_t *d, Cmd &cmd, Config &cfg) {
  if (c.kind == Kind::V1R0 || c.kind == Kind::V1R1) {
    // py: FanLampEncoderV1R0.convert_to_enc
    if (c.kind == Kind::V1R1)
      for (int i = 8; i < 14; ++i)
        if (d[i]) return false;
    uint16_t gi = le16(d + 1);
    cfg = Config();
    cfg.index = (uint8_t) ((gi & 0x0F00) >> 8);
    cfg.id = gi & 0xF0FF;
    cmd = Cmd();
    cmd.cmd = d[0];
    cmd.param = d[7];
    cmd.args[0] = d[3];
    cmd.args[1] = d[4];
    cmd.args[2] = d[5];
    cmd.args[3] = d[6];
    return true;
  }
  // py: FanLampEncoderV1.convert_to_enc
  uint16_t seed = be16(d + 10);
  uint8_t seed8 = (uint8_t) seed;
  if (crc16_ccitt(d, 12, seed ^ 0xFFFF) != be16(d + 12)) return false;
  if (v1_get_arg2(c, d[0], d[5]) != d[5]) return false;
  if ((c.xor1 ? (uint8_t) (seed8 ^ 1) : seed8) != d[9]) return false;
  uint16_t gi = le16(d + 1);
  cfg = Config();
  cfg.index = (uint8_t) ((gi & 0x0F00) >> 8);
  cfg.id = (uint32_t) (gi & 0xF0FF) | ((uint32_t) (seed8 ^ d[8]) << 16);
  cfg.tx_count = d[6];
  cfg.seed = seed;
  cmd = Cmd();
  cmd.cmd = d[0];
  if (cmd.cmd != 0x28) {
    cmd.param = d[7];
    cmd.args[0] = d[3];
    cmd.args[1] = d[4];
    if (cmd.cmd == 0x22) cmd.args[2] = d[5];
  } else {
    cmd.param = c.arg2 == 0x00 ? 0x00 : d[7];
    if ((cfg.id & 0xFF) != d[3] || ((cfg.id >> 8) & 0xF0) != d[4]) return false;
  }
  return true;
}

static void v1_from_enc(const Codec &c, const Cmd &cmd, const Config &cfg, uint8_t *o) {
  if (c.kind == Kind::V1R0 || c.kind == Kind::V1R1) {
    // py: FanLampEncoderV1R0.convert_from_enc
    put_le16(o + 1, (uint16_t) (cfg.id | ((uint32_t) cfg.index << 8)));
    o[0] = cmd.cmd;
    o[3] = cmd.args[0];
    o[4] = cmd.args[1];
    o[5] = cmd.args[2];
    o[6] = cmd.args[3];
    o[7] = cmd.param;
    uint8_t *t = o + 8;
    if (c.kind == Kind::V1R1) {
      memset(t, 0, 6);
    } else if (cmd.args[3] == 0) {
      uint8_t tr[6] = {(uint8_t) (cmd.args[2] ? 0x05 : 0x02), 0, 0, 0, (uint8_t) (cmd.args[2] ? 0x02 : 0x01), 0};
      memcpy(t, tr, 6);
    } else {
      uint8_t tr[6] = {(uint8_t) ((cfg.id >> 8) & 0xFF), (uint8_t) (cfg.id & 0xFF), 0, 0, cmd.args[3],
                       (uint8_t) (cmd.args[3] == 1 ? 1 : 0)};
      memcpy(t, tr, 6);
    }
    return;
  }
  // py: FanLampEncoderV1.convert_from_enc
  bool pair = cmd.cmd == 0x28;
  o[0] = cmd.cmd;
  put_le16(o + 1, (uint16_t) ((cfg.id & 0xF0FF) | ((uint32_t) (cfg.index & 0x0F) << 8)));
  o[3] = pair ? (uint8_t) (cfg.id & 0xFF) : cmd.args[0];
  o[4] = pair ? (uint8_t) ((cfg.id >> 8) & 0xF0) : cmd.args[1];
  o[5] = v1_get_arg2(c, cmd.cmd, cmd.args[2]);
  o[6] = cfg.tx_count;
  o[7] = (c.arg2 == 0x00 && pair) ? c.hdr[0] : cmd.param;  // py: self._header[0]
  uint8_t seed8 = (uint8_t) cfg.seed;
  o[8] = c.xor1 ? (uint8_t) (seed8 ^ 1) : (uint8_t) (seed8 ^ ((cfg.id >> 16) & 0xFF));
  o[9] = c.xor1 ? (uint8_t) (seed8 ^ 1) : seed8;
  put_be16(o + 10, cfg.seed);
  put_be16(o + 12, crc16_ccitt(o, 12, cfg.seed ^ 0xFFFF));
}

// ------------------------------------------------------------------ V2 (py: FanLampEncoderV2)

static const uint8_t XBOXES[128] = {
    0xB7, 0xFD, 0x93, 0x26, 0x36, 0x3F, 0xF7, 0xCC, 0x34, 0xA5, 0xE5, 0xF1, 0x71, 0xD8, 0x31, 0x15,
    0x04, 0xC7, 0x23, 0xC3, 0x18, 0x96, 0x05, 0x9A, 0x07, 0x12, 0x80, 0xE2, 0xEB, 0x27, 0xB2, 0x75,
    0xD0, 0xEF, 0xAA, 0xFB, 0x43, 0x4D, 0x33, 0x85, 0x45, 0xF9, 0x02, 0x7F, 0x50, 0x3C, 0x9F, 0xA8,
    0x51, 0xA3, 0x40, 0x8F, 0x92, 0x9D, 0x38, 0xF5, 0xBC, 0xB6, 0xDA, 0x21, 0x10, 0xFF, 0xF3, 0xD2,
    0xE0, 0x32, 0x3A, 0x0A, 0x49, 0x06, 0x24, 0x5C, 0xC2, 0xD3, 0xAC, 0x62, 0x91, 0x95, 0xE4, 0x79,
    0xE7, 0xC8, 0x37, 0x6D, 0x8D, 0xD5, 0x4E, 0xA9, 0x6C, 0x56, 0xF4, 0xEA, 0x65, 0x7A, 0xAE, 0x08,
    0xE1, 0xF8, 0x98, 0x11, 0x69, 0xD9, 0x8E, 0x94, 0x9B, 0x1E, 0x87, 0xE9, 0xCE, 0x55, 0x28, 0xDF,
    0x8C, 0xA1, 0x89, 0x0D, 0xBF, 0xE6, 0x42, 0x68, 0x41, 0x99, 0x2D, 0x0F, 0xB0, 0x54, 0xBB, 0x16,
};

static void v2_whiten(uint8_t *buf, size_t len, uint8_t seed, uint8_t salt) {
  for (size_t i = 0; i < len; ++i) buf[i] ^= XBOXES[((seed + i + 9) & 0x1F) + salt] ^ seed;
}

static uint16_t v2_sign(const uint8_t *buf16, uint8_t tx_count, uint16_t seed) {
  uint8_t key[16] = {(uint8_t) (seed & 0xFF), (uint8_t) (seed >> 8), tx_count, 0x0D, 0xBF, 0xE6, 0x42, 0x68,
                     0x41, 0x99, 0x2D, 0x0F, 0xB0, 0x54, 0xBB, 0x16};
  uint8_t out[16];
  aes128_encrypt_block(key, buf16, out);
  uint16_t s = le16(out);
  return s ? s : 0xFFFF;
}

// 24 byte cifrati -> 22 in chiaro
static bool v2_decrypt(const uint8_t *in, uint8_t *dec) {
  uint16_t seed = le16(in + 20);
  if (crc16_ccitt(in, 22, seed ^ 0xFFFF) != le16(in + 22)) return false;
  memcpy(dec, in, 22);
  v2_whiten(dec + 2, 18, (uint8_t) seed, (uint8_t) ((in[1] & 0x3) << 5));
  return true;
}

static void v2_encrypt(const uint8_t *dec, uint8_t *out) {
  uint16_t seed = le16(dec + 20);
  memcpy(out, dec, 22);
  v2_whiten(out + 2, 18, (uint8_t) seed, (uint8_t) ((dec[1] & 0x3) << 5));
  put_le16(out + 22, crc16_ccitt(out, 22, seed ^ 0xFFFF));
}

static bool v2_to_enc(const Codec &c, const uint8_t *d, Cmd &cmd, Config &cfg) {
  cfg = Config();
  cfg.seed = le16(d + 20);
  uint16_t sign = le16(d + 17);
  if (sign != 0 && v2_sign(d + 1, d[3], cfg.seed) != sign) return false;
  if (le16(d + 4) != c.device_type) return false;
  cfg.v2_sign = sign != 0;
  memcpy(cfg.v2_pfx, d, 3);
  cfg.tx_count = d[3];
  cfg.id = (uint32_t) d[6] | ((uint32_t) d[7] << 8) | ((uint32_t) d[8] << 16) | ((uint32_t) d[9] << 24);
  cfg.index = d[10];
  cmd = Cmd();
  cmd.cmd = d[11];
  cmd.param = d[13];
  cmd.args[0] = d[14];
  cmd.args[1] = d[15];
  cmd.args[2] = d[16];
  return true;
}

static void v2_from_enc(const Codec &c, const Cmd &cmd, const Config &cfg, uint8_t *o) {
  memcpy(o, cfg.v2_pfx, 3);
  o[3] = cfg.tx_count;
  put_le16(o + 4, c.device_type);
  o[6] = (uint8_t) cfg.id;
  o[7] = (uint8_t) (cfg.id >> 8);
  o[8] = (uint8_t) (cfg.id >> 16);
  o[9] = (uint8_t) (cfg.id >> 24);
  o[10] = cfg.index;
  o[11] = cmd.cmd;
  o[12] = 0;
  o[13] = cmd.param;
  o[14] = cmd.args[0];
  o[15] = cmd.args[1];
  o[16] = cmd.args[2];
  uint16_t sign = cfg.v2_sign ? v2_sign(o + 1, o[3], cfg.seed) : 0;
  put_le16(o + 17, sign);
  o[19] = 0;
  put_le16(o + 20, cfg.seed);
}

// ------------------------------------------------------------------ remote_v4 (py: remotes.py RemoteEncoder)
// 8 byte: arg0, id (4 byte little endian), cmd | arg1 (2 bit alti), tx_count, checksum = somma dei 7 byte

static bool rv4_to_enc(const uint8_t *d, Cmd &cmd, Config &cfg) {
  uint8_t sum = 0;
  for (int i = 0; i < 7; ++i) sum = (uint8_t) (sum + d[i]);
  if (sum != d[7]) return false;
  cfg = Config();
  cfg.tx_count = d[6];
  cfg.id = (uint32_t) d[1] | ((uint32_t) d[2] << 8) | ((uint32_t) d[3] << 16) | ((uint32_t) d[4] << 24);
  cmd = Cmd();
  cmd.cmd = d[5] & 0x3F;
  cmd.args[0] = d[0];
  cmd.args[1] = d[5] & 0xC0;
  return true;
}

static void rv4_from_enc(const Cmd &cmd, const Config &cfg, uint8_t *o) {
  o[0] = cmd.args[0];
  o[1] = (uint8_t) cfg.id;
  o[2] = (uint8_t) (cfg.id >> 8);
  o[3] = (uint8_t) (cfg.id >> 16);
  o[4] = (uint8_t) (cfg.id >> 24);
  o[5] = (uint8_t) (cmd.cmd | cmd.args[1]);
  o[6] = cfg.tx_count;
  uint8_t sum = 0;
  for (int i = 0; i < 7; ++i) sum = (uint8_t) (sum + o[i]);
  o[7] = sum;
}

// ------------------------------------------------------------------ API

// py: BleAdvCodec.decode_adv
bool decode(const Codec &c, uint8_t ble_type, const uint8_t *raw, size_t len, Cmd &cmd, Config &cfg) {
  if (ble_type != c.ble_type) return false;
  uint8_t hdr[16];
  size_t hl = full_header(c, hdr);
  if (len < hl || len - hl != data_len(c)) return false;
  if (memcmp(raw, hdr, hl) != 0) return false;
  const uint8_t *enc = raw + hl;
  uint8_t dec[24];
  if (c.kind == Kind::RemoteV4) return rv4_to_enc(enc, cmd, cfg);
  if (c.kind == Kind::V2) {
    if (!v2_decrypt(enc, dec)) return false;
    return v2_to_enc(c, dec, cmd, cfg);
  }
  if (!v1_decrypt(c, enc, data_len(c), dec)) return false;
  return v1_to_enc(c, dec, cmd, cfg);
}

const Codec *decode_adv(const uint8_t *adv, size_t len, Cmd &cmd, Config &cfg) {
  AdField f[8];
  size_t n = parse_ad(adv, len, f, 8);
  // py: BleAdvAdvertisement.FromRaw: primo campo di tipo 03/05/07/16/FF
  for (size_t i = 0; i < n; ++i) {
    uint8_t t = f[i].type;
    if (t != 0x03 && t != 0x05 && t != 0x07 && t != 0x16 && t != 0xFF) continue;
    for (auto &c : CODECS)
      if (decode(c, t, f[i].data, f[i].len, cmd, cfg)) return &c;
    return nullptr;
  }
  return nullptr;
}

bool encode_raw(const Codec &c, const Cmd &cmd, const Config &cfg, Bytes &raw) {
  uint8_t hdr[16];
  size_t hl = full_header(c, hdr);
  uint8_t dec[24], enc[24];
  size_t el;
  if (c.kind == Kind::RemoteV4) {
    rv4_from_enc(cmd, cfg, enc);
    el = 8;
  } else if (c.kind == Kind::V2) {
    v2_from_enc(c, cmd, cfg, dec);
    v2_encrypt(dec, enc);
    el = 24;
  } else {
    v1_from_enc(c, cmd, cfg, dec);
    el = v1_encrypt(c, dec, enc);
  }
  raw.assign(hdr, hdr + hl);
  raw.insert(raw.end(), enc, enc + el);
  return true;
}

// py: BleAdvAdvertisement.to_raw
bool encode_adv(const Codec &c, const Cmd &cmd, const Config &cfg, Bytes &adv) {
  Bytes raw;
  if (!encode_raw(c, cmd, cfg, raw)) return false;
  adv.clear();
  if (c.ad_flag >= 0) {
    adv.push_back(0x02);
    adv.push_back(0x01);
    adv.push_back((uint8_t) c.ad_flag);
  }
  adv.push_back((uint8_t) (raw.size() + 1));
  adv.push_back(c.ble_type);
  adv.insert(adv.end(), raw.begin(), raw.end());
  return adv.size() <= 31;
}

// Nomi dalle tabelle di traduzione (TRANS_FANLAMP_*) di fanlamp.py
const char *cmd_name(uint8_t cmd) {
  switch (cmd) {
    case 0x04: return "luminosità + (passo)";
    case 0x05: return "luminosità - (passo)";
    case 0x06: return "temperatura - (passo)";
    case 0x07: return "temperatura + (passo)";
    case 0x09: return "luce: commuta";
    case 0x10: return "luce on";
    case 0x11: return "luce off";
    case 0x12: return "luce 2 on";
    case 0x13: return "luce 2 off";
    case 0x15: return "ventilatore: direzione";
    case 0x16: return "ventilatore: oscillazione";
    case 0x1E: return "RGB: effetto on";
    case 0x1F: return "RGB: effetto off";
    case 0x21: return "luce: freddo/caldo";
    case 0x22: return "RGB: colore";
    case 0x23: return "modalità notte";
    case 0x28: return "abbinamento";
    case 0x31: return "ventilatore: velocità (3)";
    case 0x32: return "ventilatore: velocità (6)";
    case 0x33: return "ventilatore: preset";
    case 0x41: return "timer";
    case 0x45: return "dissocia";
    case 0x47: return "ventilatore: on/commuta";
    case 0x51: return "timer";
    case 0x6F: return "tutto off";
    default: return "comando";
  }
}

// py: remotes.py TRANS
static const char *rv4_cmd_name(uint8_t cmd) {
  switch (cmd) {
    case 0x02: return "temperatura + (passo)";
    case 0x03: return "temperatura - (passo)";
    case 0x06: return "luce off";
    case 0x07: return "ciclo CCT/luminosità";
    case 0x08: return "luce on";
    case 0x0A: return "luminosità + (passo)";
    case 0x0B: return "luminosità - (passo)";
    case 0x10: return "modalità notte";
    case 0x13: return "luce 2: commuta";
    default: return "comando";
  }
}

const char *cmd_name(const Codec &c, uint8_t cmd) { return c.kind == Kind::RemoteV4 ? rv4_cmd_name(cmd) : cmd_name(cmd); }

std::string describe(const Codec &c, const Cmd &cmd, const Config &cfg) {
  char s[160];
  snprintf(s, sizeof(s), "cmd 0x%02X (%s) args [%u,%u,%u,%u] - id 0x%08lX idx %u tx %u", cmd.cmd, cmd_name(c, cmd.cmd),
           cmd.args[0], cmd.args[1], cmd.args[2], cmd.args[3], (unsigned long) cfg.id, cfg.index, cfg.tx_count);
  return c.kind == Kind::RemoteV4 ? std::string(s) : describe(cmd, cfg);
}

std::string describe(const Cmd &cmd, const Config &cfg) {
  char s[160];
  snprintf(s, sizeof(s), "cmd 0x%02X (%s) param 0x%02X args [%u,%u,%u,%u] - id 0x%08lX idx %u tx %u seed 0x%04X",
           cmd.cmd, cmd_name(cmd.cmd), cmd.param, cmd.args[0], cmd.args[1], cmd.args[2], cmd.args[3],
           (unsigned long) cfg.id, cfg.index, cfg.tx_count, cfg.seed);
  return s;
}

}  // namespace fanlamp
}  // namespace proto
