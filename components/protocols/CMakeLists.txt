# Componente PURO C++: nessuna dipendenza da ESP-IDF, compilabile e testabile su PC (test/host).
idf_component_register(
    SRCS "src/hexutil.cpp" "src/adv.cpp" "src/text.cpp"
    INCLUDE_DIRS "include")
