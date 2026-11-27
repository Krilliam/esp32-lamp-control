# Logica applicativa indipendente dall'hardware (dipende solo da protocols e cJSON).
idf_component_register(
    SRCS "src/radio.cpp" "src/detector.cpp" "src/hub.cpp"
    INCLUDE_DIRS "include"
    REQUIRES protocols json)
