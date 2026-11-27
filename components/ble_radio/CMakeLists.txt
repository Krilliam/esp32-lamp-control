# Backend radio BLE con NimBLE (ESP32 / ESP32-S3). Implementa hub::IRadio.
idf_component_register(
    SRCS "src/nimble_radio.cpp"
    INCLUDE_DIRS "include"
    REQUIRES hub bt esp_timer
    PRIV_REQUIRES esp_hw_support)
