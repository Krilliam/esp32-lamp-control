// API REST per la pagina web: telecomandi, pulsanti, apprendimento, prova.
#include <vector>
#include "http_util.h"
#include "routes.h"

namespace webui {

bool authorized(httpd_req_t *) { return true; }
esp_err_t send_unauthorized(httpd_req_t *req) { return send_error(req, 401, "token mancante o errato"); }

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

static esp_err_t h_learn_status(httpd_req_t *req) { return send_json(req, 200, g_ctx.hub->learn_status_json()); }

static esp_err_t h_learn_cancel(httpd_req_t *req) {
  AUTH();
  g_ctx.hub->learn_cancel();
  return ok_id(req, 0);
}

void register_api_routes() {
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
