// Hub telecomandi BLE per plafoniere — versione Linux (Banana Pi M2 Zero, Raspberry Pi Zero 2 W, ...).
// Stessa logica del firmware ESP32 (components/protocols, components/hub, components/alexa); qui
// cambiano solo gli "strati hardware": radio HCI, file al posto della NVS, server HTTP, thread.
#include <getopt.h>
#include <sys/stat.h>
#include <chrono>
#include <cstdlib>
#include <random>
#include <thread>
#include "alexa_linux.h"
#include "esp_log.h"
#include "file_store.h"
#include "hci_radio.h"
#include "hub/hub.h"
#include "hub/random.h"
#include "log.h"
#include "settings.h"
#include "web.h"

#ifndef LAMP_HUB_VERSION
#define LAMP_HUB_VERSION "1.0.0-linux"
#endif

static const char *TAG = "main";

static int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static uint32_t rnd32() {
  static std::mt19937 g(std::random_device{}());
  return (uint32_t) g();
}

static void usage() {
  printf("uso: lamp-hub [--data DIR] [--www DIR] [--hci N] [--port P] [--iface IF] [--board NOME] [--debug]\n"
         "  --data   cartella della configurazione (default /var/lib/lamp-hub)\n"
         "  --www    cartella della pagina web (default /opt/lamp-hub/www)\n"
         "  --hci    indice del controller Bluetooth, hciN (default 0)\n"
         "  --port   porta HTTP (default 80, necessaria per Alexa)\n"
         "  --iface  interfaccia di rete (default wlan0)\n");
}

int main(int argc, char **argv) {
  lh::Options opt;
  std::string board = "linux";
  static option longopts[] = {{"data", required_argument, nullptr, 'd'}, {"www", required_argument, nullptr, 'w'},
                              {"hci", required_argument, nullptr, 'b'},  {"port", required_argument, nullptr, 'p'},
                              {"iface", required_argument, nullptr, 'i'}, {"board", required_argument, nullptr, 'n'},
                              {"debug", no_argument, nullptr, 'g'},     {"help", no_argument, nullptr, 'h'},
                              {nullptr, 0, nullptr, 0}};
  int c;
  while ((c = getopt_long(argc, argv, "", longopts, nullptr)) != -1) {
    switch (c) {
      case 'd': opt.data_dir = optarg; break;
      case 'w': opt.www_dir = optarg; break;
      case 'b': opt.hci = atoi(optarg); break;
      case 'p': opt.port = atoi(optarg); break;
      case 'i': opt.iface = optarg; break;
      case 'n': board = optarg; break;
      case 'g': opt.debug = true; break;
      default: usage(); return c == 'h' ? 0 : 2;
    }
  }
  lh::log_set_debug(opt.debug);
  ESP_LOGI(TAG, "=== Hub telecomandi lampade %s (%s) ===", LAMP_HUB_VERSION, board.c_str());
  mkdir(opt.data_dir.c_str(), 0700);
  lh::settings_load(opt.data_dir);
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 0);  // l'ora di sistema arriva già da NTP (systemd-timesyncd)

  static lh::FileStore store(opt.data_dir);
  static lh::HciRadio radio;
  hub::random32 = rnd32;
  static hub::Hub hub(radio, store, now_ms);
  hub.begin();

  lh::ScanParams sp{lh::settings().scan_interval, lh::settings().scan_window, lh::settings().scan_lite};
  if (!radio.begin(opt.hci, sp, lh::settings().bt_mac))
    ESP_LOGE(TAG, "radio BLE non avviata: la pagina funziona, ma niente scansione/trasmissione (vedi README)");

  // pacchetti ricevuti -> hub, e tick periodico
  std::thread([] {
    hub::AdvPacket p;
    int64_t last = 0;
    for (;;) {
      if (radio.receive(p, 50)) hub.process_adv(p);
      if (now_ms() - last >= 100) {
        hub.tick();
        last = now_ms();
      }
    }
  }).detach();

  lh::alexa_start(&hub, &store, opt.iface);

  lh::WebContext ctx;
  ctx.hub = &hub;
  ctx.radio = &radio;
  ctx.opt = opt;
  ctx.board = board;
  ctx.version = LAMP_HUB_VERSION;
  ctx.started = std::chrono::steady_clock::now();
  lh::web_run(ctx);
  return 1;  // web_run ritorna solo in caso di errore: systemd riavvia il servizio
}
