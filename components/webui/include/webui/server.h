#pragma once
#include "hub/hub.h"

namespace ble_radio { class NimbleRadio; }

namespace webui {

struct Context {
  hub::Hub *hub = nullptr;
  ble_radio::NimbleRadio *radio = nullptr;
  const char *fw_version = "";
};

bool start(const Context &ctx);

}  // namespace webui
