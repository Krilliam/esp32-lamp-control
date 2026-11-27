# Logica applicativa indipendente dall'hardware (dipende solo da protocols e cJSON).
idf_component_register(
    SRCS "src/radio.cpp" "src/detector.cpp" "src/model.cpp" "src/hub.cpp"
         "src/drivers/raw_driver.cpp" "src/drivers/fanlamp_driver.cpp"
    INCLUDE_DIRS "include"
    REQUIRES protocols json log)
