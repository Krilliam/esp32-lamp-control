// API REST per la pagina web: telecomandi, pulsanti, apprendimento, prova.
#include <cstring>
#include <vector>
#include "alexa/alexa_hue.h"
#include "ble_radio/nimble_radio.h"
#include "esp_log.h"
#include "http_util.h"
#include "platform/settings.h"
#include "platform/wifi.h"
#include "routes.h"

static const char *TAG = "api";

namespace webui {

static bool token_eq(const std::string &a, const std::string &b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (size_t i = 0; i < a.size(); ++i) d |= (unsigned char) (a[i] ^ b[i]);
  return d == 0;
}

// Token accettato in: "Authorization: Bearer <t>", "X-Api-Token: <t>" oppure "?token=<t>"
bool authorized(httpd_req_t *req) {
  const std::string &tok = platform::settings().token;
  if (tok.empty()) return true;
  char h[96];
  if (httpd_req_get_hdr_value_str(req, "Authorization", h, sizeof(h)) == ESP_OK) {
    const char *v = h;
    if (strncasecmp(v, "Bearer ", 7) == 0) v += 7;
    if (token_eq(v, tok)) return true;
  }
  if (httpd_req_get_hdr_value_str(req, "X-Api-Token", h, sizeof(h)) == ESP_OK && token_eq(h, tok)) return true;
  std::string q;
  if (query_param(req, "token", q) && token_eq(q, tok)) return true;
  return false;
}

esp_err_t send_unauthorized(httpd_req_t *req) {
  httpd_resp_set_hdr(req, "WWW-Authenticate", "Bearer");
  return send_error(req, 401, "token mancante o errato");
}

// Legge il corpo JSON; in caso di errore invia la risposta e ritorna nullptr
static cJSON *json_body(httpd_req_t *req) {
  std::string body;
  if (!read_body(req, body, 16384)) {
    send_error(req, 413, "corpo troppo grande o non leggibile");
    return nullptr;
  }
  cJSON *j = cJSON_Parse(body.c_str());
  if (!j) send_error(req, 400, "JSON non valido");
  return j;
}

static int get_int(const cJSON *j, const char *k, int def = 0) {
  const cJSON *v = cJSON_GetObjectItem(j, k);
  if (cJSON_IsNumber(v)) return v->valueint;
  if (cJSON_IsString(v)) return atoi(v->valuestring);
  return def;
}

static std::vector<int> get_ids(const cJSON *j) {
  std::vector<int> ids;
  const cJSON *it;
  cJSON_ArrayForEach(it, cJSON_GetObjectItem(j, "ids")) if (cJSON_IsNumber(it)) ids.push_back(it->valueint);
  return ids;
}

static esp_err_t ok_id(httpd_req_t *req, int id) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  if (id) cJSON_AddNumberToObject(o, "id", id);
  return send_json(req, 200, o);
}

#define AUTH()                                         \
  do {                                                 \
    if (!authorized(req)) return send_unauthorized(req); \
  } while (0)

// ---------------------------------------------------------------- telecomandi

static esp_err_t h_remotes_full(httpd_req_t *req) {
  AUTH();
  return send_json(req, 200, g_ctx.hub->remotes_json(true));
}

static esp_err_t h_remote_save(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  int id = get_int(j, "id");
  const char *key = cJSON_GetStringValue(cJSON_GetObjectItem(j, "key"));
  const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(j, "name"));
  bool ok;
  if (id) {
    ok = g_ctx.hub->update_remote(id, j, err);
  } else if (key) {
    id = g_ctx.hub->create_remote_from_detected(key, name ? name : "", err);
    ok = id != 0;
  } else {
    id = g_ctx.hub->create_remote(j, err);
    ok = id != 0;
  }
  cJSON_Delete(j);
  if (!ok) return send_error(req, 400, err.c_str());
  return ok_id(req, id);
}

static esp_err_t h_remote_delete(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  bool ok = g_ctx.hub->delete_remote(get_int(j, "id"));
  cJSON_Delete(j);
  return ok ? ok_id(req, 0) : send_error(req, 404, "telecomando non trovato");
}

static esp_err_t h_remote_reorder(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  g_ctx.hub->reorder_remotes(get_ids(j));
  cJSON_Delete(j);
  return ok_id(req, 0);
}

// ---------------------------------------------------------------- pulsanti

static esp_err_t h_button_save(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  int rid = get_int(j, "remote_id"), bid = get_int(j, "id");
  bool ok;
  if (bid) {
    ok = g_ctx.hub->update_button(rid, bid, j, err);
  } else {
    bid = g_ctx.hub->add_button(rid, j, err);
    ok = bid != 0;
  }
  cJSON_Delete(j);
  if (!ok) return send_error(req, 400, err.c_str());
  return ok_id(req, bid);
}

static esp_err_t h_button_delete(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  bool ok = g_ctx.hub->delete_button(get_int(j, "remote_id"), get_int(j, "id"));
  cJSON_Delete(j);
  return ok ? ok_id(req, 0) : send_error(req, 404, "pulsante non trovato");
}

static esp_err_t h_button_reorder(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  bool ok = g_ctx.hub->reorder_buttons(get_int(j, "remote_id"), get_ids(j));
  cJSON_Delete(j);
  return ok ? ok_id(req, 0) : send_error(req, 404, "telecomando non trovato");
}

static int press_http_status(hub::PressStatus s) {
  switch (s) {
    case hub::PressStatus::Ok: return 200;
    case hub::PressStatus::NotFound: return 404;
    case hub::PressStatus::Busy: return 409;
    default: return 500;
  }
}

static esp_err_t h_button_test(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  auto st = g_ctx.hub->press(get_int(j, "remote_id"), get_int(j, "id"), "web", err);
  cJSON_Delete(j);
  if (st != hub::PressStatus::Ok) return send_error(req, press_http_status(st), err.c_str());
  return ok_id(req, 0);
}

// ---------------------------------------------------------------- apprendimento

static esp_err_t h_learn_start(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(j, "name"));
  bool ok = g_ctx.hub->learn_start(get_int(j, "remote_id"), get_int(j, "button_id"), name ? name : "", err);
  cJSON_Delete(j);
  if (!ok) return send_error(req, 400, err.c_str());
  return send_json(req, 200, g_ctx.hub->learn_status_json());
}

static esp_err_t h_learn_status(httpd_req_t *req) {
  AUTH();
  return send_json(req, 200, g_ctx.hub->learn_status_json());
}

static esp_err_t h_learn_cancel(httpd_req_t *req) {
  AUTH();
  g_ctx.hub->learn_cancel();
  return ok_id(req, 0);
}

// ---------------------------------------------------------------- endpoint pubblici

// POST /api/press {"remote":"salotto","button":"on"}   oppure   GET /api/press?remote=salotto&button=on
static esp_err_t h_press(httpd_req_t *req) {
  AUTH();
  std::string remote, button;
  if (req->method == HTTP_POST && req->content_len > 0) {
    cJSON *j = json_body(req);
    if (!j) return ESP_OK;
    const char *r = cJSON_GetStringValue(cJSON_GetObjectItem(j, "remote"));
    const char *b = cJSON_GetStringValue(cJSON_GetObjectItem(j, "button"));
    remote = r ? r : "";
    button = b ? b : "";
    cJSON_Delete(j);
  }
  if (remote.empty()) query_param(req, "remote", remote);
  if (button.empty()) query_param(req, "button", button);
  if (remote.empty() || button.empty()) return send_error(req, 400, "servono i campi \"remote\" e \"button\"");

  auto res = g_ctx.hub->press_by_name(remote, button, "api");
  cJSON *o = cJSON_CreateObject();
  int status;
  switch (res.status) {
    case hub::PressStatus::Ok: status = 200; break;
    case hub::PressStatus::NotFound: status = 404; break;
    case hub::PressStatus::Busy: status = 409; break;
    default: status = 500; break;
  }
  cJSON_AddBoolToObject(o, "ok", status == 200);
  cJSON_AddStringToObject(o, "status", hub::press_status_text(res.status));
  if (!res.remote.empty()) cJSON_AddStringToObject(o, "remote", res.remote.c_str());
  if (!res.button.empty()) cJSON_AddStringToObject(o, "button", res.button.c_str());
  if (status != 200) cJSON_AddStringToObject(o, "error", res.error.c_str());
  if (status == 404) {
    cJSON *arr = cJSON_AddArrayToObject(o, res.remote_found ? "buttons" : "remotes");
    for (auto &c : res.candidates) cJSON_AddItemToArray(arr, cJSON_CreateString(c.c_str()));
  }
  ESP_LOGI(TAG, "press remote='%s' button='%s' -> %d %s", remote.c_str(), button.c_str(), status, res.error.c_str());
  return send_json(req, status, o);
}

static esp_err_t h_remotes(httpd_req_t *req) {
  AUTH();
  return send_json(req, 200, g_ctx.hub->remotes_json(false));
}

// ---------------------------------------------------------------- impostazioni

static esp_err_t h_settings_get(httpd_req_t *req) {
  AUTH();
  auto &s = platform::settings();
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "token_set", !s.token.empty());
  cJSON_AddStringToObject(o, "bt_mac", s.bt_mac.c_str());
  cJSON_AddStringToObject(o, "public_addr", g_ctx.radio->public_addr().str().c_str());
  cJSON_AddNumberToObject(o, "scan_interval", s.scan_interval);
  cJSON_AddNumberToObject(o, "scan_window", s.scan_window);
  return send_json(req, 200, o);
}

static esp_err_t h_settings_set(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  auto &s = platform::settings();
  bool reboot = false;
  const cJSON *t = cJSON_GetObjectItem(j, "token");
  if (cJSON_IsString(t)) {
    if (strlen(t->valuestring) > 64) {
      cJSON_Delete(j);
      return send_error(req, 400, "token troppo lungo (max 64)");
    }
    s.token = t->valuestring;
    ESP_LOGW(TAG, "token API %s", s.token.empty() ? "rimosso" : "impostato");
  }
  const cJSON *m = cJSON_GetObjectItem(j, "bt_mac");
  if (cJSON_IsString(m)) {
    hub::BdAddr a;
    if (*m->valuestring && !hub::BdAddr::parse(m->valuestring, a)) {
      cJSON_Delete(j);
      return send_error(req, 400, "MAC non valido (formato AA:BB:CC:DD:EE:FF)");
    }
    std::string v = *m->valuestring ? a.str() : "";
    if (v != s.bt_mac) reboot = true;
    s.bt_mac = v;
  }
  const cJSON *si = cJSON_GetObjectItem(j, "scan_interval");
  const cJSON *sw = cJSON_GetObjectItem(j, "scan_window");
  bool scan_changed = false;
  if (cJSON_IsNumber(si) && si->valueint >= 10 && si->valueint <= 1000) {
    s.scan_interval = (uint16_t) si->valueint;
    scan_changed = true;
  }
  if (cJSON_IsNumber(sw) && sw->valueint >= 10 && sw->valueint <= 1000) {
    s.scan_window = (uint16_t) sw->valueint;
    scan_changed = true;
  }
  if (s.scan_window > s.scan_interval) s.scan_window = s.scan_interval;
  cJSON_Delete(j);
  platform::settings_save();
  if (scan_changed) g_ctx.radio->set_scan_params({s.scan_interval, s.scan_window});
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  cJSON_AddBoolToObject(o, "reboot_required", reboot);
  return send_json(req, 200, o);
}

// ---------------------------------------------------------------- fanlamp

static esp_err_t h_fanlamp_info(httpd_req_t *req) {
  AUTH();
  std::string rid;
  query_param(req, "remote_id", rid);
  return send_json(req, 200, g_ctx.hub->fanlamp_info_json(atoi(rid.c_str())));
}

static esp_err_t h_fanlamp_create(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(j, "name"));
  const char *variant = cJSON_GetStringValue(cJSON_GetObjectItem(j, "variant"));
  int id = g_ctx.hub->create_virtual_fanlamp(name ? name : "", variant ? variant : "", get_int(j, "index"), err);
  cJSON_Delete(j);
  if (!id) return send_error(req, 400, err.c_str());
  return ok_id(req, id);
}

// ---------------------------------------------------------------- diagnostica

static esp_err_t h_diag_watch(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  const char *key = cJSON_GetStringValue(cJSON_GetObjectItem(j, "key"));
  g_ctx.hub->diag_watch(key ? key : "");
  cJSON_Delete(j);
  return ok_id(req, 0);
}

static esp_err_t h_diag_history(httpd_req_t *req) {
  AUTH();
  return send_json(req, 200, g_ctx.hub->diag_json());
}

static esp_err_t h_diag_send(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  auto st = g_ctx.hub->diag_send(j, err);
  cJSON_Delete(j);
  if (st != hub::PressStatus::Ok) return send_error(req, press_http_status(st), err.c_str());
  return ok_id(req, 0);
}

// ---------------------------------------------------------------- backup

static esp_err_t h_export(httpd_req_t *req) {
  AUTH();
  httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=\"lampade-backup.json\"");
  return send_json(req, 200, g_ctx.hub->export_json());
}

static esp_err_t h_import(httpd_req_t *req) {
  AUTH();
  std::string mode;
  bool replace = query_param(req, "mode", mode) && mode == "replace";
  std::string body;
  if (!read_body(req, body, 60000)) return send_error(req, 413, "file troppo grande");
  cJSON *j = cJSON_Parse(body.c_str());
  if (!j) return send_error(req, 400, "JSON non valido");
  std::string err;
  int n = 0;
  bool ok = g_ctx.hub->import_json(j, replace, err, &n);
  cJSON_Delete(j);
  if (!ok) return send_error(req, 400, err.c_str());
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", true);
  cJSON_AddNumberToObject(o, "imported", n);
  return send_json(req, 200, o);
}

static esp_err_t h_reset(httpd_req_t *req) {
  AUTH();
  g_ctx.hub->factory_reset();
  return ok_id(req, 0);
}

// ---------------------------------------------------------------- Alexa

static esp_err_t h_alexa_get(httpd_req_t *req) {
  AUTH();
  return send_json(req, 200, alexa::config_json());
}

static esp_err_t h_alexa_set(httpd_req_t *req) {
  AUTH();
  cJSON *j = json_body(req);
  if (!j) return ESP_OK;
  std::string err;
  bool ok = alexa::set_config(j, err);
  cJSON_Delete(j);
  if (!ok) return send_error(req, 400, err.c_str());
  return send_json(req, 200, alexa::config_json());
}

void register_api_routes() {
  add_route("/api/alexa", HTTP_GET, h_alexa_get);
  add_route("/api/alexa", HTTP_POST, h_alexa_set);
  add_route("/api/diag/watch", HTTP_POST, h_diag_watch);
  add_route("/api/diag/history", HTTP_GET, h_diag_history);
  add_route("/api/diag/send", HTTP_POST, h_diag_send);
  add_route("/api/config/export", HTTP_GET, h_export);
  add_route("/api/config/import", HTTP_POST, h_import);
  add_route("/api/config/reset", HTTP_POST, h_reset);
  add_route("/api/fanlamp/info", HTTP_GET, h_fanlamp_info);
  add_route("/api/fanlamp/create", HTTP_POST, h_fanlamp_create);
  add_route("/api/press", HTTP_POST, h_press);
  add_route("/api/press", HTTP_GET, h_press);
  add_route("/api/remotes", HTTP_GET, h_remotes);
  add_route("/api/settings", HTTP_GET, h_settings_get);
  add_route("/api/settings", HTTP_POST, h_settings_set);
  add_route("/api/remotes/full", HTTP_GET, h_remotes_full);
  add_route("/api/remote/save", HTTP_POST, h_remote_save);
  add_route("/api/remote/delete", HTTP_POST, h_remote_delete);
  add_route("/api/remote/reorder", HTTP_POST, h_remote_reorder);
  add_route("/api/button/save", HTTP_POST, h_button_save);
  add_route("/api/button/delete", HTTP_POST, h_button_delete);
  add_route("/api/button/reorder", HTTP_POST, h_button_reorder);
  add_route("/api/button/test", HTTP_POST, h_button_test);
  add_route("/api/learn/start", HTTP_POST, h_learn_start);
  add_route("/api/learn/status", HTTP_GET, h_learn_status);
  add_route("/api/learn/cancel", HTTP_POST, h_learn_cancel);
}

}  // namespace webui
