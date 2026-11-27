#include "protocols/hexutil.h"
#include "protocols/text.h"
#include "test.h"

using namespace proto;

void test_text() {
  CHECK_EQ(slugify("Telecomando salotto"), std::string("telecomando-salotto"));
  CHECK_EQ(slugify("  Luminosità SU!! "), std::string("luminosita-su"));
  CHECK_EQ(slugify("Città / Perché  è"), std::string("citta-perche-e"));
  CHECK_EQ(slugify("ÀÉÌÒÙ ñ ç ß"), std::string("aeiou-n-c-ss"));
  CHECK_EQ(slugify("telecomando-salotto"), std::string("telecomando-salotto"));
  CHECK_EQ(slugify("Luce 💡 cucina"), std::string("luce-cucina"));
  CHECK(match_name(slugify("SALOTTO"), "telecomando-salotto") == NameMatch::Partial);
  CHECK(match_name(slugify("telecomando-salotto"), "telecomando-salotto") == NameMatch::Exact);
  CHECK(match_name(slugify("Telecomando Salotto"), "telecomando-salotto") == NameMatch::Exact);
  CHECK(match_name("lotto", "telecomando-salotto") == NameMatch::None);
  CHECK(match_name("on", "on") == NameMatch::Exact);
  CHECK(match_name("su", "luminosita-su") == NameMatch::Partial);
  CHECK(match_name("", "on") == NameMatch::None);
  Bytes b;
  CHECK(from_hex("0055ABA1000B5F0B", b) && b.size() == 8 && b[2] == 0xAB);
  CHECK(from_hex("F0.08.20:80 b8", b) && b.size() == 5 && b[4] == 0xB8);
  CHECK_EQ(to_hex(b), std::string("F0082080B8"));
  CHECK(!from_hex("0F0", b));
}
