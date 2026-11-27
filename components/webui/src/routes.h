#pragma once
#include "esp_http_server.h"
#include "webui/server.h"

namespace webui {

extern Context g_ctx;
void add_route(const char *uri, httpd_method_t method, esp_err_t (*fn)(httpd_req_t *));
void register_api_routes();
void register_ota_routes();
void schedule_reboot();
// Controllo del token (se impostato)
bool authorized(httpd_req_t *req);
esp_err_t send_unauthorized(httpd_req_t *req);

}  // namespace webui
