// Server HTTP della versione Linux: stesse API del firmware ESP32 (components/webui), così la
// pagina web (cartella data/) è identica. Libreria: cpp-httplib (header-only, licenza MIT).
#include "web.h"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <thread>
#include "alexa/hue_core.h"
#include "cJSON.h"
#include "esp_log.h"
#include "file_store.h"
#include "httplib.h"
#include "log.h"
#include "settings.h"
#include "sysinfo.h"

static const char *TAG = "web";

namespace lh {

using httplib::Request;
using httplib::Response;

static WebContext C;

// ---------------------------------------------------------------- helper

static void send_json(Response &res, int status, const std::string &body) {
  res.status = status;
  res.set_header("Cache-Control", "no-store");
  res.set_content(body, "application/json");
}

static void send_json(Response &res, int status, cJSON *o) {
  char *s = cJSON_PrintUnformatted(o);
  send_json(res, status, std::string(s ? s : "{}"));
  cJSON_free(s);
  cJSON_Delete(o);
}

static void send_error(Response &res, int status, const std::string &msg) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", false);
  cJSON_AddStringToObject(o, "error", msg.c_str());
  send_json(res, status, o);
}

static void ok_id(Response &res, int id) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  if (id) cJSON_AddNumberToObject(o, "id", id);
  send_json(res, 200, o);
}

static bool token_eq(const std::string &a, const std::string &b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); ++i) d |= (unsigned char) (a[i] ^ b[i]);
  return d == 0;
}

static bool authorized(const Request &req) {
  const std::string &tok = settings().token;
  if (tok.empty()) return true;
  std::string h = req.get_header_value("Authorization");
  if (strncasecmp(h.c_str(), "Bearer ", 7) == 0) h = h.substr(7);
  if (!h.empty() && token_eq(h, tok)) return true;
  if (token_eq(req.get_header_value("X-Api-Token"), tok)) return true;
  return req.has_param("token") && token_eq(req.get_param_value("token"), tok);
}

// Avvolge un handler protetto da token
template <typename F>
static httplib::Server::Handler protect(F f) {
  return [f](const Request &req, Response &res) {
    if (!authorized(req)) {
      res.set_header("WWW-Authenticate", "Bearer");
      return send_error(res, 401, "token mancante o errato");
    }
    f(req, res);
  };
}

// Corpo JSON (nullptr = risposta di errore già inviata)
static cJSON *json_body(const Request &req, Response &res) {
  cJSON *j = cJSON_Parse(req.body.c_str());
  if (!j) send_error(res, 400, "JSON non valido");
  return j;
}

static int get_int(const cJSON *j, const char *k) {
  const cJSON *v = cJSON_GetObjectItem(j, k);
  if (cJSON_IsNumber(v)) return v->valueint;
  if (cJSON_IsString(v)) return atoi(v->valuestring);
  return 0;
}

static std::vector<int> get_ids(const cJSON *j) {
  std::vector<int> ids;
  const cJSON *it;
  cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "ids")) if (cJSON_IsNumber(it)) ids.push_back(it->valueint);
  return ids;
}

static int press_status_http(hub::PressStatus s) {
  switch (s) {
    case hub::PressStatus::Ok: return 200;
    case hub::PressStatus::NotFound: return 404;
    case hub::PressStatus::Busy: return 409;
    default: return 500;
  }
}

static const char *str(const cJSON *j, const char *k) { return cJSON_GetStringValue(cJSON_GetObjectItem(j, k)); }

// ---------------------------------------------------------------- handler

static void h_status(const Request &req, Response &res) {
  cJSON *o = cJSON_CreateObject();
  std::string ip = iface_ip(C.opt.iface);
  cJSON *w = cJSON_AddObjectToObject(o, "wifi");
  cJSON_AddBoolToObject(w, "connected", !ip.empty());
  cJSON_AddStringToObject(w, "ssid", wifi_ssid(C.opt.iface).c_str());
  cJSON_AddStringToObject(w, "ip", ip.c_str());
  cJSON_AddNumberToObject(w, "rssi", wifi_rssi(C.opt.iface));
  cJSON_AddBoolToObject(w, "ap", false);
  cJSON_AddStringToObject(w, "ap_ssid", "");
  cJSON_AddStringToObject(o, "hostname", host_name().c_str());
  cJSON_AddStringToObject(o, "version", C.version);
  cJSON_AddStringToObject(o, "platform", "linux");
  cJSON_AddStringToObject(o, "board", C.board.c_str());
  auto up = std::chrono::steady_clock::now() - C.started;
  cJSON_AddNumberToObject(o, "uptime_s", (double) std::chrono::duration_cast<std::chrono::seconds>(up).count());
  double mem = (double) mem_available();
  cJSON_AddNumberToObject(o, "heap_free", mem);
  cJSON_AddNumberToObject(o, "heap_min", mem);
  cJSON *b = cJSON_AddObjectToObject(o, "ble");
  cJSON_AddBoolToObject(b, "ready", C.radio->ready());
  cJSON_AddBoolToObject(b, "busy", C.radio->busy());
  cJSON_AddStringToObject(b, "public_addr", C.radio->public_addr().str().c_str());
  cJSON_AddNumberToObject(b, "dropped", C.radio->dropped());
  cJSON_AddBoolToObject(o, "fs", true);
  cJSON_AddBoolToObject(o, "auth_required", !settings().token.empty());
  cJSON_AddBoolToObject(o, "authorized", authorized(req));
  send_json(res, 200, o);
}

static void h_press(const Request &req, Response &res) {
  std::string remote, button;
  if (!req.body.empty()) {
    cJSON *j = cJSON_Parse(req.body.c_str());
    if (j) {
      if (const char *r = str(j, "remote")) remote = r;
      if (const char *b = str(j, "button")) button = b;
      cJSON_Delete(j);
    }
  }
  if (remote.empty()) remote = req.get_param_value("remote");
  if (button.empty()) button = req.get_param_value("button");
  if (remote.empty() || button.empty()) return send_error(res, 400, "servono i campi \"remote\" e \"button\"");
  auto r = C.hub->press_by_name(remote, button, "api");
  int status = press_status_http(r.status);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", status == 200);
  cJSON_AddStringToObject(o, "status", hub::press_status_text(r.status));
  if (!r.remote.empty()) cJSON_AddStringToObject(o, "remote", r.remote.c_str());
  if (!r.button.empty()) cJSON_AddStringToObject(o, "button", r.button.c_str());
  if (status != 200) cJSON_AddStringToObject(o, "error", r.error.c_str());
  if (status == 404) {
    cJSON *arr = cJSON_AddArrayToObject(o, r.remote_found ? "buttons" : "remotes");
    for (auto &c : r.candidates) cJSON_AddItemToArray(arr, cJSON_CreateString(c.c_str()));
  }
  ESP_LOGI(TAG, "press remote='%s' button='%s' -> %d %s", remote.c_str(), button.c_str(), status, r.error.c_str());
  send_json(res, status, o);
}

static void h_settings_get(const Request &, Response &res) {
  auto &s = settings();
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "token_set", !s.token.empty());
  cJSON_AddStringToObject(o, "bt_mac", s.bt_mac.c_str());
  cJSON_AddStringToObject(o, "public_addr", C.radio->public_addr().str().c_str());
  cJSON_AddNumberToObject(o, "scan_interval", s.scan_interval);
  cJSON_AddNumberToObject(o, "scan_window", s.scan_window);
  cJSON_AddBoolToObject(o, "scan_lite", s.scan_lite);
  cJSON_AddNumberToObject(o, "ble_reports", C.radio->reports());
  send_json(res, 200, o);
}

static void h_settings_set(const Request &req, Response &res) {
  cJSON *j = json_body(req, res);
  if (!j) return;
  auto &s = settings();
  bool restart = false, scan = false;
  if (const char *t = str(j, "token")) {
    if (strlen(t) > 64) {
      cJSON_Delete(j);
      return send_error(res, 400, "token troppo lungo (max 64)");
    }
    s.token = t;
    ESP_LOGW(TAG, "token API %s", s.token.empty() ? "rimosso" : "impostato");
  }
  if (const char *m = str(j, "bt_mac")) {
    hub::BdAddr a;
    if (*m && !hub::BdAddr::parse(m, a)) {
      cJSON_Delete(j);
      return send_error(res, 400, "MAC non valido (formato AA:BB:CC:DD:EE:FF)");
    }
    std::string v = *m ? a.str() : "";
    restart = v != s.bt_mac;
    s.bt_mac = v;
  }
  int si = get_int(j, "scan_interval"), sw = get_int(j, "scan_window");
  if (si >= 10 && si <= 1000) s.scan_interval = (uint16_t) si, scan = true;
  if (sw >= 10 && sw <= 1000) s.scan_window = (uint16_t) sw, scan = true;
  if (s.scan_window > s.scan_interval) s.scan_window = s.scan_interval;
  const cJSON *sl = cJSON_GetObjectItem(j, "scan_lite");
  if (cJSON_IsBool(sl)) s.scan_lite = cJSON_IsTrue(sl), scan = true;
  cJSON_Delete(j);
  settings_save();
  if (scan) C.radio->set_scan_params({s.scan_interval, s.scan_window, s.scan_lite});
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  cJSON_AddBoolToObject(o, "reboot_required", restart);
  send_json(res, 200, o);
}

static void h_remote_save(const Request &req, Response &res) {
  cJSON *j = json_body(req, res);
  if (!j) return;
  std::string err;
  int id = get_int(j, "id");
  const char *key = str(j, "key");
  const char *name = str(j, "name");
  bool ok;
  if (id) {
    ok = C.hub->update_remote(id, j, err);
  } else if (key) {
    id = C.hub->create_remote_from_detected(key, name ? name : "", err);
    ok = id != 0;
  } else {
    id = C.hub->create_remote(j, err);
    ok = id != 0;
  }
  cJSON_Delete(j);
  ok ? ok_id(res, id) : send_error(res, 400, err);
}

static void h_button_save(const Request &req, Response &res) {
  cJSON *j = json_body(req, res);
  if (!j) return;
  std::string err;
  int rid = get_int(j, "remote_id"), bid = get_int(j, "id");
  bool ok;
  if (bid) {
    ok = C.hub->update_button(rid, bid, j, err);
  } else {
    bid = C.hub->add_button(rid, j, err);
    ok = bid != 0;
  }
  cJSON_Delete(j);
  ok ? ok_id(res, bid) : send_error(res, 400, err);
}

// Riavvio = uscita del processo: systemd lo riavvia (Restart=always)
static void restart_later() {
  std::thread([] {
    std::this_thread::sleep_for(std::chrono::milliseconds(700));
    ESP_LOGW(TAG, "riavvio del servizio");
    exit(0);
  }).detach();
}

void web_run(const WebContext &ctx) {
  C = ctx;
  static httplib::Server svr;
  svr.new_task_queue = [] { return new httplib::ThreadPool(4); };
  svr.set_payload_max_length(64 * 1024);
  auto &hub = *C.hub;

  svr.Get("/api/status", h_status);
  svr.Get("/api/detected", protect([&](const Request &req, Response &res) {
            send_json(res, 200, hub.detected_json(req.get_param_value("all") == "1"));
          }));
  svr.Post("/api/detected/clear", protect([&](const Request &, Response &res) { hub.clear_detected(); ok_id(res, 0); }));
  svr.Get("/api/log", protect([](const Request &req, Response &res) {
            send_json(res, 200, log_json((uint32_t) strtoul(req.get_param_value("since").c_str(), nullptr, 10)));
          }));
  svr.Post("/api/reboot", protect([](const Request &, Response &res) {
             ok_id(res, 0);
             restart_later();
           }));
  svr.Get("/api/remotes", protect([&](const Request &, Response &res) { send_json(res, 200, hub.remotes_json(false)); }));
  svr.Get("/api/remotes/full", protect([&](const Request &, Response &res) { send_json(res, 200, hub.remotes_json(true)); }));
  svr.Post("/api/remote/save", protect(h_remote_save));
  svr.Post("/api/remote/delete", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             bool ok = hub.delete_remote(get_int(j, "id"));
             cJSON_Delete(j);
             ok ? ok_id(res, 0) : send_error(res, 404, "telecomando non trovato");
           }));
  svr.Post("/api/remote/reorder", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             hub.reorder_remotes(get_ids(j));
             cJSON_Delete(j);
             ok_id(res, 0);
           }));
  svr.Post("/api/button/save", protect(h_button_save));
  svr.Post("/api/button/delete", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             bool ok = hub.delete_button(get_int(j, "remote_id"), get_int(j, "id"));
             cJSON_Delete(j);
             ok ? ok_id(res, 0) : send_error(res, 404, "pulsante non trovato");
           }));
  svr.Post("/api/button/reorder", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             bool ok = hub.reorder_buttons(get_int(j, "remote_id"), get_ids(j));
             cJSON_Delete(j);
             ok ? ok_id(res, 0) : send_error(res, 404, "telecomando non trovato");
           }));
  svr.Post("/api/button/test", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             std::string err;
             const char *src = str(j, "source");  // il bridge Matter usa "matter"
             auto st = hub.press(get_int(j, "remote_id"), get_int(j, "id"), src ? src : "web", err);
             cJSON_Delete(j);
             st == hub::PressStatus::Ok ? ok_id(res, 0) : send_error(res, press_status_http(st), err);
           }));
  svr.Post("/api/learn/start", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             std::string err;
             const char *name = str(j, "name");
             bool ok = hub.learn_start(get_int(j, "remote_id"), get_int(j, "button_id"), name ? name : "", err);
             cJSON_Delete(j);
             ok ? send_json(res, 200, hub.learn_status_json()) : send_error(res, 400, err);
           }));
  svr.Get("/api/learn/status", protect([&](const Request &, Response &res) { send_json(res, 200, hub.learn_status_json()); }));
  svr.Post("/api/learn/cancel", protect([&](const Request &, Response &res) {
             hub.learn_cancel();
             ok_id(res, 0);
           }));
  svr.Post("/api/press", protect(h_press));
  svr.Get("/api/press", protect(h_press));
  svr.Get("/api/settings", protect(h_settings_get));
  svr.Post("/api/settings", protect(h_settings_set));
  svr.Get("/api/fanlamp/info", protect([&](const Request &req, Response &res) {
            send_json(res, 200, hub.fanlamp_info_json(atoi(req.get_param_value("remote_id").c_str())));
          }));
  svr.Post("/api/fanlamp/create", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             std::string err;
             const char *name = str(j, "name");
             const char *variant = str(j, "variant");
             int id = hub.create_virtual_fanlamp(name ? name : "", variant ? variant : "", get_int(j, "index"), err);
             cJSON_Delete(j);
             id ? ok_id(res, id) : send_error(res, 400, err);
           }));
  svr.Post("/api/diag/watch", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             const char *key = str(j, "key");
             hub.diag_watch(key ? key : "");
             cJSON_Delete(j);
             ok_id(res, 0);
           }));
  svr.Get("/api/diag/history", protect([&](const Request &, Response &res) { send_json(res, 200, hub.diag_json()); }));
  svr.Post("/api/diag/send", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             std::string err;
             auto st = hub.diag_send(j, err);
             cJSON_Delete(j);
             st == hub::PressStatus::Ok ? ok_id(res, 0) : send_error(res, press_status_http(st), err);
           }));
  svr.Get("/api/config/export", protect([&](const Request &, Response &res) {
            res.set_header("Content-Disposition", "attachment; filename=\"lampade-backup.json\"");
            send_json(res, 200, hub.export_json());
          }));
  svr.Post("/api/config/import", protect([&](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             std::string err;
             int n = 0;
             bool ok = hub.import_json(j, req.get_param_value("mode") == "replace", err, &n);
             cJSON_Delete(j);
             if (!ok) return send_error(res, 400, err);
             cJSON *o = cJSON_CreateObject();
             cJSON_AddBoolToObject(o, "ok", true);
             cJSON_AddNumberToObject(o, "imported", n);
             send_json(res, 200, o);
           }));
  svr.Post("/api/config/reset", protect([&](const Request &, Response &res) {
             hub.factory_reset();
             ok_id(res, 0);
           }));
  svr.Get("/api/alexa", protect([](const Request &, Response &res) { send_json(res, 200, alexa::core().config_json()); }));
  svr.Post("/api/alexa", protect([](const Request &req, Response &res) {
             cJSON *j = json_body(req, res);
             if (!j) return;
             std::string err;
             bool ok = alexa::core().set_config(j, err);
             cJSON_Delete(j);
             ok ? send_json(res, 200, alexa::core().config_json()) : send_error(res, 400, err);
           }));

  // Bridge Matter (servizio separato lamp-hub-matter): codice di abbinamento per Google Home / Alexa / Apple
  svr.Get("/api/matter", protect([](const Request &, Response &res) {
            std::string js;
            if (!read_file(C.opt.data_dir + "/matter-pairing.json", js))
              return send_error(res, 404, "bridge Matter non installato o non avviato");
            send_json(res, 200, js);
          }));

  // ---- API Philips Hue emulata (Alexa): senza token, dopo tutte le nostre /api/...
  auto hue_off = [](Response &res) { res.status = 404; };
  svr.Get("/description.xml", [&](const Request &, Response &res) {
    if (!alexa::core().enabled()) return hue_off(res);
    res.set_content(alexa::core().description_xml(iface_ip(C.opt.iface)), "text/xml");
  });
  svr.Post(R"(/api/?)", [&](const Request &req, Response &res) {
    if (!alexa::core().enabled()) return hue_off(res);
    ESP_LOGI(TAG, "Hue: registrazione da %s (%s)", req.remote_addr.c_str(), req.get_header_value("User-Agent").c_str());
    res.set_content(alexa::core().register_response(req.body), "application/json");
  });
  svr.Get(R"(/api/(.+))", [&](const Request &req, Response &res) {
    if (!alexa::core().enabled()) return send_error(res, 404, "risorsa non trovata");
    res.set_content(alexa::core().handle_get(req.path), "application/json");
  });
  svr.Put(R"(/api/(.+))", [&](const Request &req, Response &res) {
    if (!alexa::core().enabled()) return hue_off(res);
    // Qualunque programma in rete che parla "Philips Hue" (non solo Alexa) può arrivare qui: registriamo chi è
    ESP_LOGI(TAG, "Hue: comando da %s (%s): %s %s", req.remote_addr.c_str(),
             req.get_header_value("User-Agent").c_str(), req.path.c_str(), req.body.c_str());
    res.set_content(alexa::core().handle_put(req.path, req.body), "application/json");
  });

  // ---- pagina web (cartella data/ installata in www_dir)
  if (!svr.set_mount_point("/", C.opt.www_dir)) ESP_LOGE(TAG, "cartella della pagina web non trovata: %s", C.opt.www_dir.c_str());

  ESP_LOGI(TAG, "server HTTP sulla porta %d (pagina: %s)", C.opt.port, C.opt.www_dir.c_str());
  if (!svr.listen("0.0.0.0", C.opt.port))
    ESP_LOGE(TAG, "impossibile ascoltare sulla porta %d (serve root/CAP_NET_BIND_SERVICE, o porta occupata)", C.opt.port);
}

}  // namespace lh
