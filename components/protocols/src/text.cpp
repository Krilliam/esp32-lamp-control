#include "protocols/text.h"
#include <cstdint>

namespace proto {

// Traslitterazione dei caratteri Latin-1 Supplement (U+00C0..U+00FF) e di alcuni Latin Extended-A.
static const char *translit(uint32_t cp) {
  static const char *latin1[64] = {
      "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",   // C0-CF
      "d", "n", "o", "o", "o", "o", "o", "x", "o", "u", "u", "u", "u", "y", "th", "ss",  // D0-DF
      "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",   // E0-EF
      "d", "n", "o", "o", "o", "o", "o", "",  "o", "u", "u", "u", "u", "y", "th", "y",   // F0-FF
  };
  if (cp >= 0xC0 && cp <= 0xFF) return latin1[cp - 0xC0];
  if (cp >= 0x100 && cp <= 0x17F) {
    // Latin Extended-A: approssimazione per gruppi
    static const struct { uint16_t from, to; const char *s; } ranges[] = {
        {0x100, 0x105, "a"}, {0x106, 0x10D, "c"}, {0x10E, 0x111, "d"}, {0x112, 0x11B, "e"},
        {0x11C, 0x123, "g"}, {0x124, 0x127, "h"}, {0x128, 0x131, "i"}, {0x134, 0x135, "j"},
        {0x136, 0x138, "k"}, {0x139, 0x142, "l"}, {0x143, 0x14B, "n"}, {0x14C, 0x151, "o"},
        {0x152, 0x153, "oe"}, {0x154, 0x159, "r"}, {0x15A, 0x161, "s"}, {0x162, 0x167, "t"},
        {0x168, 0x173, "u"}, {0x174, 0x175, "w"}, {0x176, 0x178, "y"}, {0x179, 0x17E, "z"},
    };
    for (auto &r : ranges)
      if (cp >= r.from && cp <= r.to) return r.s;
  }
  return nullptr;
}

std::string slugify(const std::string &in) {
  std::string out;
  bool dash = false;
  auto put = [&](char c) {
    if (c == '-') {
      if (!out.empty()) dash = true;
      return;
    }
    if (dash) {
      out.push_back('-');
      dash = false;
    }
    out.push_back(c);
  };
  for (size_t i = 0; i < in.size();) {
    uint8_t c = (uint8_t) in[i];
    uint32_t cp;
    size_t n;
    if (c < 0x80) {
      cp = c;
      n = 1;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < in.size()) {
      cp = ((c & 0x1F) << 6) | (in[i + 1] & 0x3F);
      n = 2;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < in.size()) {
      cp = ((c & 0x0F) << 12) | ((in[i + 1] & 0x3F) << 6) | (in[i + 2] & 0x3F);
      n = 3;
    } else if ((c & 0xF8) == 0xF0 && i + 3 < in.size()) {
      cp = 0x10000;  // emoji ecc.: trattati come separatori
      n = 4;
    } else {
      cp = '?';
      n = 1;
    }
    i += n;
    if (cp < 0x80) {
      char ch = (char) cp;
      if (ch >= 'A' && ch <= 'Z') ch = (char) (ch - 'A' + 'a');
      if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
        put(ch);
      else
        put('-');
    } else if (const char *t = translit(cp)) {
      if (*t == 0) put('-');
      for (; *t; ++t) put(*t);
    } else {
      put('-');
    }
  }
  return out;
}

NameMatch match_name(const std::string &query, const std::string &name) {
  if (query.empty()) return NameMatch::None;
  if (query == name) return NameMatch::Exact;
  // Sequenza di parole intere: "salotto" in "telecomando-salotto", "luce-su" in "luce-su-grande"
  size_t pos = 0;
  while ((pos = name.find(query, pos)) != std::string::npos) {
    bool left_ok = pos == 0 || name[pos - 1] == '-';
    size_t end = pos + query.size();
    bool right_ok = end == name.size() || name[end] == '-';
    if (left_ok && right_ok) return NameMatch::Partial;
    ++pos;
  }
  return NameMatch::None;
}

}  // namespace proto
