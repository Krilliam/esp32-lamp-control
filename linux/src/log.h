#pragma once
#include <cstdint>
#include <string>
namespace lh {
void log_set_debug(bool on);
std::string log_json(uint32_t since);  // {"next":N,"lines":[...]} come sul firmware
}  // namespace lh
