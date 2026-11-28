#pragma once
#include <string>
#include "hub/hub.h"
#include "hub/store.h"
namespace lh {
// Avvia il bridge Hue emulato (logica comune in components/alexa/hue_core.cpp): thread dei comandi + SSDP.
void alexa_start(hub::Hub *hub, hub::IKeyValueStore *store, const std::string &iface);
}
