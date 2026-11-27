# Servizi di piattaforma ESP-IDF: log, Wi-Fi + captive portal + mDNS, LittleFS, NVS, OTA.
idf_component_register(
    SRCS "src/logbuf.cpp" "src/wifi.cpp" "src/fs.cpp" "src/nvs_store.cpp" "src/settings.cpp"
    INCLUDE_DIRS "include"
    REQUIRES hub json esp_wifi esp_netif nvs_flash esp_event
    PRIV_REQUIRES lwip esp_timer mdns littlefs esp_hw_support)
