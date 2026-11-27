#pragma once
// Log su seriale + buffer circolare in RAM (consultabile dalla pagina "Log").
#include <cstdint>
#include <string>

namespace platform {

void logbuf_init();
// Restituisce JSON {"next":N,"lines":[...]} con le righe con numero di sequenza >= since.
std::string logbuf_json(uint32_t since);

}  // namespace platform
