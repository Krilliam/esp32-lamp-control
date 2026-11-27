#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace proto {

using Bytes = std::vector<uint8_t>;

// "0055ABA1" -> {0x00,0x55,0xAB,0xA1}. Accetta anche separatori '.', ':', ' ', '-'.
bool from_hex(const std::string &hex, Bytes &out);
std::string to_hex(const uint8_t *data, size_t len, char sep = 0);
inline std::string to_hex(const Bytes &b, char sep = 0) { return to_hex(b.data(), b.size(), sep); }

}  // namespace proto
