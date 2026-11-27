# Progetto ESP-IDF standard: compilabile sia con PlatformIO (framework = espidf)
# sia con `idf.py build` (necessario in futuro per esp-matter).
cmake_minimum_required(VERSION 3.16)

set(PROJECT_VER "1.0.0")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(lamp_hub)
