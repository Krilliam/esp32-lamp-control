#include "protocols/hexutil.h"

namespace proto {

static int nib(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool from_hex(const std::string &hex, Bytes &out) {
  out.clear();
  int hi = -1;
  size_t start = (hex.size() > 1 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) ? 2 : 0;
  for (size_t i = start; i < hex.size(); ++i) {
    char c = hex[i];
    if (c == '.' || c == ':' || c == ' ' || c == '-') {
      if (hi >= 0) return false;  // separatore a metà byte
      continue;
    }
    int v = nib(c);
    if (v < 0) return false;
    if (hi < 0) {
      hi = v;
    } else {
      out.push_back((uint8_t) ((hi << 4) | v));
      hi = -1;
    }
  }
  return hi < 0;
}

std::string to_hex(const uint8_t *data, size_t len, char sep) {
  static const char *digits = "0123456789ABCDEF";
  std::string s;
  s.reserve(len * (sep ? 3 : 2));
  for (size_t i = 0; i < len; ++i) {
    if (sep && i) s.push_back(sep);
    s.push_back(digits[data[i] >> 4]);
    s.push_back(digits[data[i] & 0x0F]);
  }
  return s;
}

}  // namespace proto
