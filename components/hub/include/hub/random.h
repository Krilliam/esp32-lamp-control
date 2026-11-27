#pragma once
#include <cstdint>
namespace hub {
// Sorgente di numeri casuali (main la collega a esp_random()).
extern uint32_t (*random32)();
}  // namespace hub
