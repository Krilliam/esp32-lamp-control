idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES hub alexa ble_radio platform webui nvs_flash esp_timer esp_app_format app_update esp_hw_support)
