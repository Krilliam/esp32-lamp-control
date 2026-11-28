# Integrazione Alexa locale: emulazione di un bridge Philips Hue (API v1 + scoperta SSDP).
# Gli Echo (anche Echo Dot 3a gen) trovano le "lampadine" in rete locale senza cloud né skill.
idf_component_register(
    SRCS "src/alexa_hue.cpp" "src/hue_core.cpp"
    INCLUDE_DIRS "include"
    REQUIRES hub esp_http_server
    PRIV_REQUIRES json lwip esp_wifi esp_netif platform log freertos)
