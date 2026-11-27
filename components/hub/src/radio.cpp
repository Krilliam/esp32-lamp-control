#include "hub/radio.h"
#include <cstdio>

namespace hub {

std::string BdAddr::str() const {
  char s[18];
  snprintf(s, sizeof(s), "%02X:%02X:%02X:%02X:%02X:%02X", b[0], b[1], b[2], b[3], b[4], b[5]);
  return s;
}

bool BdAddr::parse(const std::string &s, BdAddr &out) {
  unsigned v[6];
  if (sscanf(s.c_str(), "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6 &&
      sscanf(s.c_str(), "%2x-%2x-%2x-%2x-%2x-%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6 &&
      sscanf(s.c_str(), "%2x%2x%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
    return false;
  for (int i = 0; i < 6; ++i) out.b[i] = (uint8_t) v[i];
  return true;
}

const char *BdAddr::random_kind() const {
  switch (b[0] >> 6) {
    case 3: return "static";
    case 1: return "resolvable-private";
    case 0: return "non-resolvable-private";
    default: return "reserved";
  }
}

}  // namespace hub
