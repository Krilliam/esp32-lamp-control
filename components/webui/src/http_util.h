#pragma once
#include <string>
#include "cJSON.h"
#include "esp_http_server.h"

namespace webui {

esp_err_t send_json(httpd_req_t *req, int status, const std::string &body);
esp_err_t send_json(httpd_req_t *req, int status, cJSON *obj);  // libera obj
esp_err_t send_error(httpd_req_t *req, int status, const char *msg);
// Legge tutto il corpo (max `max` byte). false se troppo grande / errore.
bool read_body(httpd_req_t *req, std::string &out, size_t max = 16384);
// Parametro della query string (decodificato da %XX e '+')
bool query_param(httpd_req_t *req, const char *key, std::string &out);
std::string url_decode(const std::string &s);
const char *status_text(int status);

}  // namespace webui
