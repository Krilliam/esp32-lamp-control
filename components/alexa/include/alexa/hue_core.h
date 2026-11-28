#pragma once
// Logica PORTABILE del bridge Philips Hue emulato (usata dal firmware ESP32 e dalla versione Linux).
// Nessuna dipendenza da ESP-IDF: socket SSDP, server HTTP e thread sono forniti dalla piattaforma.
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "hub/hub.h"
#include "hub/store.h"

struct cJSON;

namespace alexa {

struct Device {
  int id = 0;
  std::string name;
  int remote_id = 0;
  int on_btn = 0, off_btn = 0, up_btn = 0, down_btn = 0;
  bool on = false;  // stato (RAM)
  int bri = 254;
};

// Pressione da eseguire (in coda, una dopo l'altra)
struct Action {
  int remote_id = 0, button_id = 0, times = 0;
};

class HueCore {
 public:
  using Enqueue = std::function<void(const Action &)>;

  void init(hub::Hub *hub, hub::IKeyValueStore *store, const uint8_t mac[6], Enqueue enqueue);
  bool enabled() const { return enabled_; }

  std::string config_json();
  bool set_config(const cJSON *body, std::string &err);

  // HTTP (API Hue v1). `uri` è il percorso completo, es. "/api/xyz/lights/1/state"
  std::string description_xml(const std::string &ip);
  std::string register_response(const std::string &body);
  std::string handle_get(const std::string &uri);
  std::string handle_put(const std::string &uri, const std::string &body);

  // SSDP
  static bool is_hue_msearch(const char *pkt);
  std::string ssdp_response(const std::string &ip) const;

  // Esegue un'azione (bloccante: attende che la radio sia libera). Da chiamare nel thread/task di lavoro.
  void run_action(const Action &a);

 private:
  Device *find(int id);
  cJSON *config_obj();
  cJSON *light_json(const Device &d);
  cJSON *lights_json();
  std::string hue_error(int type, const std::string &addr, const char *desc);
  void on_press(const hub::Remote &r, const hub::Button &b, const std::string &source);
  void enqueue(int rid, int bid, int times);

  hub::Hub *hub_ = nullptr;
  hub::IKeyValueStore *store_ = nullptr;
  Enqueue enqueue_;
  std::mutex mtx_;
  bool enabled_ = false;
  std::vector<Device> devices_;
  uint8_t mac_[6] = {0};
  char mac_hex_[13] = {0};
};

HueCore &core();

}  // namespace alexa
