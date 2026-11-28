#pragma once
#include <chrono>
#include <string>
#include "hci_radio.h"
#include "hub/hub.h"
#include "settings.h"

namespace lh {

struct WebContext {
  hub::Hub *hub = nullptr;
  HciRadio *radio = nullptr;
  Options opt;
  std::string board;
  const char *version = "";
  std::chrono::steady_clock::time_point started;
};

void web_run(const WebContext &ctx);  // bloccante

}  // namespace lh
