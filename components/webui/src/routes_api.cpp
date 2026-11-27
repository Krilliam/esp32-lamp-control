#include "http_util.h"
#include "routes.h"

namespace webui {

bool authorized(httpd_req_t *) { return true; }
esp_err_t send_unauthorized(httpd_req_t *req) { return send_error(req, 401, "token mancante o errato"); }

void register_api_routes() {}

}  // namespace webui
