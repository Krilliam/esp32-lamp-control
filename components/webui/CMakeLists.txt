# Server HTTP: pagina web (LittleFS), API REST, /api/press.
idf_component_register(
    SRCS "src/server.cpp" "src/http_util.cpp" "src/routes_api.cpp" "src/ota.cpp"
    INCLUDE_DIRS "include"
    REQUIRES hub
    PRIV_REQUIRES esp_http_server json platform alexa ble_radio esp_timer app_update esp_system esp_app_format esp_partition)
