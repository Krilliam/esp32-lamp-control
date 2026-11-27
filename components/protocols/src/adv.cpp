#include "protocols/adv.h"
#include <cstring>

namespace proto {

size_t parse_ad(const uint8_t *buf, size_t len, AdField *fields, size_t max_fields) {
  size_t n = 0, pos = 0;
  while (pos + 1 < len && n < max_fields) {
    uint8_t flen = buf[pos];
    if (flen == 0) break;
    if (pos + 1 + flen > len) break;
    fields[n].type = buf[pos + 1];
    fields[n].data = buf + pos + 2;
    fields[n].len = flen - 1;
    fields[n].offset = (uint8_t) (pos + 2);
    ++n;
    pos += 1 + flen;
  }
  return n;
}

AdSummary summarize_ad(const uint8_t *buf, size_t len) {
  AdSummary s;
  AdField f[12];
  size_t n = parse_ad(buf, len, f, 12);
  for (size_t i = 0; i < n; ++i) {
    switch (f[i].type) {
      case AD_FLAGS:
        if (f[i].len >= 1) {
          s.has_flags = true;
          s.flags = f[i].data[0];
        }
        break;
      case AD_MANUFACTURER:
        if (!s.has_mfr && f[i].len >= 2) {
          s.has_mfr = true;
          s.company = (uint16_t) (f[i].data[0] | (f[i].data[1] << 8));
          s.mfr_payload = f[i].data + 2;
          s.mfr_payload_len = f[i].len - 2;
          s.mfr_offset = f[i].offset + 2;
        }
        break;
      case AD_NAME_SHORT:
      case AD_NAME_COMPLETE: {
        size_t l = f[i].len < sizeof(s.name) - 1 ? f[i].len : sizeof(s.name) - 1;
        memcpy(s.name, f[i].data, l);
        s.name[l] = 0;
        break;
      }
      default:
        break;
    }
    if (s.main_type == 0 && (f[i].type == 0x03 || f[i].type == 0x05 || f[i].type == 0x07 ||
                             f[i].type == 0x16 || f[i].type == 0xFF)) {
      s.main_type = f[i].type;
      s.main_data = f[i].data;
      s.main_len = f[i].len;
    }
  }
  return s;
}

}  // namespace proto
