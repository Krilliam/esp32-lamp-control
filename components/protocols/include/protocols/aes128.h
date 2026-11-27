#pragma once
// AES-128, sola cifratura di un blocco (ECB). Implementazione portabile, usata per la
// firma dei pacchetti FanLamp v3 (su ESP32 è più che sufficiente: 1 blocco per comando).
#include <cstdint>

namespace proto {
void aes128_encrypt_block(const uint8_t key[16], const uint8_t in[16], uint8_t out[16]);
}
