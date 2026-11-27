#include "http_util.h"
#include <cstdlib>
#include <vector>

namespace webui {

const char *status_text(int s) {
  switch (s) {
    case 200: return "200 OK";
    case 201: return "201 Created";
    case 400: return "400 Bad Request";
    case 401: return "401 Unauthorized";
    case 404: return "404 Not Found";
    case 409: return "409 Conflict";
    case 413: return "413 Payload Too Large";
    case 500: return "500 Internal Server Error";
    case 503: return "503 Service Unavailable";
    default: return "200 OK";
  }
}

esp_err_t send_json(httpd_req_t *req, int status, const std::string &body) {
  httpd_resp_set_status(req, status_text(status));
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, body.data(), body.size());
}

esp_err_t send_json(httpd_req_t *req, int status, cJSON *obj) {
  char *s = cJSON_PrintUnformatted(obj);
  std::string body = s ? s : "{}";
  cJSON_free(s);
  cJSON_Delete(obj);
  return send_json(req, status, body);
}

esp_err_t send_error(httpd_req_t *req, int status, const char *msg) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddBoolToObject(o, "ok", false);
  cJSON_AddStringToObject(o, "error", msg);
  return send_json(req, status, o);
}

bool read_body(httpd_req_t *req, std::string &out, size_t max) {
  out.clear();
  if (req->content_len > max) return false;
  out.resize(req->content_len);
  size_t got = 0;
  while (got < req->content_len) {
    int r = httpd_req_recv(req, &out[got], req->content_len - got);
    if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (r <= 0) return false;
    got += r;
  }
  return true;
}

std::string url_decode(const std::string &s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') {
      o.push_back(' ');
    } else if (s[i] == '%' && i + 2 < s.size()) {
      char h[3] = {s[i + 1], s[i + 2], 0};
      o.push_back((char) strtol(h, nullptr, 16));
      i += 2;
    } else {
      o.push_back(s[i]);
    }
  }
  return o;
}

bool query_param(httpd_req_t *req, const char *key, std::string &out) {
  size_t len = httpd_req_get_url_query_len(req);
  if (!len) return false;
  std::vector<char> q(len + 1);
  if (httpd_req_get_url_query_str(req, q.data(), len + 1) != ESP_OK) return false;
  std::vector<char> v(len + 1);
  if (httpd_query_key_value(q.data(), key, v.data(), len + 1) != ESP_OK) return false;
  out = url_decode(v.data());
  return true;
}

}  // namespace webui
