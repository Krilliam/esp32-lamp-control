// Test del porting FanLamp sui vettori ufficiali di ha-ble-adv (tests/codecs/test_fanlamp.py).
#include <cstring>
#include "fanlamp_vectors.h"
#include "protocols/aes128.h"
#include "protocols/fanlamp.h"
#include "test.h"
#include "protocols/adv.h"

using namespace proto;
using namespace proto::fanlamp;

// Risolve un nome di test (variante o codec) -> codec + parametri attesi (py: dyn_codec_params)
static const Codec *resolve(const char *name, const Variant **var) {
  *var = find_variant(name);
  if (*var) return find_codec((*var)->codec_id);
  return find_codec(name);
}

static std::string enc_repr(const Cmd &c) {
  char s[96];
  int n = snprintf(s, sizeof(s), "cmd: 0x%02X, param: 0x%02X, args: [%u,%u,%u", c.cmd, c.param, c.args[0], c.args[1],
                   c.args[2]);
  if (c.args[3]) n += snprintf(s + n, sizeof(s) - n, ",%u,0", c.args[3]);
  snprintf(s + n, sizeof(s) - n, "]");
  return s;
}

static std::string conf_repr(const Config &c) {
  char s[96];
  snprintf(s, sizeof(s), "id: 0x%08lX, index: %u, tx: %u, seed: 0x%04X", (unsigned long) c.id, c.index, c.tx_count,
           c.seed);
  return s;
}

static void test_aes() {
  // FIPS-197 appendice C.1
  uint8_t key[16], pt[16], ct[16], exp[16];
  Bytes b;
  from_hex("000102030405060708090a0b0c0d0e0f", b);
  memcpy(key, b.data(), 16);
  from_hex("00112233445566778899aabbccddeeff", b);
  memcpy(pt, b.data(), 16);
  from_hex("69c4e0d86a7b0430d8cdb78070b4c55a", b);
  memcpy(exp, b.data(), 16);
  aes128_encrypt_block(key, pt, ct);
  CHECK(memcmp(ct, exp, 16) == 0);
}

void test_fanlamp() {
  test_aes();
  // CRC-CCITT come binascii.crc_hqx: crc_hqx(b"123456789", 0xFFFF) == 0x29B1
  CHECK_EQ(crc16_ccitt((const uint8_t *) "123456789", 9, 0xFFFF), (uint16_t) 0x29B1);
  // Commento in fanlamp.py: 0xA5BE = crc16([0x98, 0x43, 0xAF, 0x0B, 0x46], 0xFFFF)
  const uint8_t m[5] = {0x98, 0x43, 0xAF, 0x0B, 0x46};
  CHECK_EQ(crc16_ccitt(m, 5, 0xFFFF), (uint16_t) 0xA5BE);

  size_t ncodecs;
  const Codec *all = codecs(&ncodecs);
  int base_ok = 0;
  for (auto &v : BASE_VECTORS) {
    const Variant *var;
    const Codec *c = resolve(v.name, &var);
    if (!c) {
      printf("codec sconosciuto nel test: %s\n", v.name);
      g_fail++;
      continue;
    }
    Bytes raw;
    from_hex(v.data, raw);
    Cmd cmd;
    Config cfg;
    bool ok = decode(*c, (uint8_t) v.ble_type, raw.data(), raw.size(), cmd, cfg);
    if (!ok) {
      printf("decodifica fallita: %s %s\n", v.name, v.data);
      g_fail++;
      continue;
    }
    if (c->kind == Kind::V2 && var) {
      CHECK(cfg.v2_sign == var->v2_sign && memcmp(cfg.v2_pfx, var->v2_pfx, 3) == 0);
      CHECK_EQ(variant_name(*c, cfg), std::string(v.name));
    }
    Bytes re;
    encode_raw(*c, cmd, cfg, re);
    if (re != raw) {
      printf("ricodifica diversa: %s\n  atteso %s\n  ottenuto %s\n", v.name, v.data, to_hex(re).c_str());
      g_fail++;
      continue;
    }
    // Ricodifica con id/index/tx diversi e seed nuovo, poi ridecodifica (come _TestEncoderBaseAll)
    Config c2 = cfg;
    c2.seed = seed_max(*c) ? 0x1234 : 0;
    c2.id += 1;
    c2.index = (uint8_t) ((c2.index + 1) % 256);
    c2.tx_count = (uint8_t) ((c2.tx_count + 10) % 125);
    Bytes re2;
    encode_raw(*c, cmd, c2, re2);
    Cmd cmd3;
    Config c3;
    CHECK(decode(*c, (uint8_t) v.ble_type, re2.data(), re2.size(), cmd3, c3));
    CHECK_EQ(c3.id, c2.id);
    CHECK(c3.index == c2.index || c3.index == 0);
    CHECK(c3.tx_count == c2.tx_count || c3.tx_count == 0);
    CHECK(enc_repr(cmd3) == enc_repr(cmd));
    // Nessun altro codec deve decodificarlo
    if (!v.dupe)
      for (size_t i = 0; i < ncodecs; ++i) {
        if (&all[i] == c) continue;
        Cmd x;
        Config y;
        if (decode(all[i], (uint8_t) v.ble_type, raw.data(), raw.size(), x, y)) {
          printf("anche %s decodifica il vettore di %s\n", all[i].id, v.name);
          g_fail++;
        }
      }
    base_ok++;
  }
  printf("fanlamp: %d/%zu vettori base ok\n", base_ok, sizeof(BASE_VECTORS) / sizeof(BASE_VECTORS[0]));

  int full_ok = 0;
  for (auto &v : FULL_VECTORS) {
    const Variant *var;
    const Codec *exp = resolve(v.name, &var);
    Bytes adv;
    from_hex(v.raw, adv);
    Cmd cmd;
    Config cfg;
    const Codec *c = decode_adv(adv.data(), adv.size(), cmd, cfg);
    if (!c || c != exp) {
      printf("decode_adv: %s -> %s (atteso %s)\n", v.raw, c ? c->id : "nessuno", exp ? exp->id : "?");
      g_fail++;
      continue;
    }
    if (enc_repr(cmd) != v.enc || conf_repr(cfg) != v.conf) {
      printf("%s: %s / %s\n  attesi %s / %s\n", v.name, enc_repr(cmd).c_str(), conf_repr(cfg).c_str(), v.enc, v.conf);
      g_fail++;
      continue;
    }
    Bytes re;
    encode_adv(*c, cmd, cfg, re);
    // confronto del solo campo dati (py: BleAdvAdvertisement.__eq__ ignora i flags)
    AdSummary a = summarize_ad(adv.data(), adv.size()), b = summarize_ad(re.data(), re.size());
    bool same = a.main_type == b.main_type && a.main_len == b.main_len && memcmp(a.main_data, b.main_data, a.main_len) == 0;
    if (v.reverse && !same) {
      printf("ricodifica diversa (full): %s %s -> %s\n", v.name, v.raw, to_hex(re).c_str());
      g_fail++;
      continue;
    }
    g_pass++;
    full_ok++;
  }
  printf("fanlamp: %d/%zu vettori completi ok\n", full_ok, sizeof(FULL_VECTORS) / sizeof(FULL_VECTORS[0]));

  // remote_v4: vettore di ha-ble-adv tests/codecs/test_remotes.py + pacchetti reali del GM-2.4G (73:70:65:65:64:6D)
  const char *rv4[] = {
      "0201190BFFF0FF00558F24040865 79",  // test_remotes.py (flags arbitrari: contano solo i dati 0xFF)
      "02011A0BFFF0FF0055ABA10201F79B",   // appreso dal corridoio
      "02011A0BFFF0FF01552F990241AB0C",   // nRF Connect: altro telecomando
      "02011A0BFFF0FF0055ABA1000B5F0B",   // esempio iniziale
      "02011A0BFFF0FF0155ABA10244472F",
  };
  const Codec *rc = find_codec("remote_v4");
  CHECK(rc != nullptr);
  for (auto h : rv4) {
    Bytes adv;
    from_hex(h, adv);
    Cmd cmd;
    Config cfg;
    const Codec *c = decode_adv(adv.data(), adv.size(), cmd, cfg);
    if (c != rc) {
      printf("remote_v4 non decodificato: %s\n", h);
      g_fail++;
      continue;
    }
    Bytes re;
    encode_adv(*c, cmd, cfg, re);
    AdSummary a = summarize_ad(adv.data(), adv.size()), b = summarize_ad(re.data(), re.size());
    CHECK(a.main_len == b.main_len && memcmp(a.main_data, b.main_data, a.main_len) == 0);
    // nuovo contatore -> checksum ricalcolato e ancora valido
    Config c2 = cfg;
    c2.tx_count = (uint8_t) (cfg.tx_count + 1);
    Bytes re2;
    encode_adv(*c, cmd, c2, re2);
    Cmd x;
    Config y;
    CHECK(decode_adv(re2.data(), re2.size(), x, y) == rc && y.tx_count == c2.tx_count && y.id == cfg.id);
  }
  Bytes a;
  from_hex("02011A0BFFF0FF0055ABA10201F79B", a);
  Cmd cmd;
  Config cfg;
  decode_adv(a.data(), a.size(), cmd, cfg);
  CHECK_EQ(cfg.id, (uint32_t) 0x02A1AB55);
  CHECK_EQ((int) cmd.cmd, 0x01);
  CHECK_EQ((int) cfg.tx_count, 0xF7);
  from_hex("02011A0BFFF0FF0055ABA10201F79C", a);  // checksum errato
  CHECK(decode_adv(a.data(), a.size(), cmd, cfg) == nullptr);
}
