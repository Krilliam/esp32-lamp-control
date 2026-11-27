#include "protocols/adv.h"
#include "test.h"

using namespace proto;

void test_adv() {
  // flags 0x1A + manufacturer FFF0 con payload 8 byte (telecomando GM-2.4G)
  Bytes b;
  from_hex("02011A0BFFF0FF0055ABA1000B5F0B", b);
  auto s = summarize_ad(b.data(), b.size());
  CHECK(s.has_flags && s.flags == 0x1A);
  CHECK(s.has_mfr && s.company == 0xFFF0);
  CHECK_EQ((int) s.mfr_payload_len, 8);
  CHECK_EQ(to_hex(s.mfr_payload, s.mfr_payload_len), std::string("0055ABA1000B5F0B"));
  CHECK_EQ((int) s.mfr_offset, 7);
  CHECK_EQ((int) s.main_type, 0xFF);
}
