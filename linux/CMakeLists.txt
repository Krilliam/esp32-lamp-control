# Versione Linux dell'hub (Banana Pi M2 Zero, Raspberry Pi Zero 2 W, qualunque Linux con Bluetooth).
# Riusa il codice portabile del firmware: components/protocols, components/hub, components/alexa (hue_core).
cmake_minimum_required(VERSION 3.16)
project(lamp_hub_linux CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE MinSizeRel)  # meno RAM in compilazione sulle schede da 512 MB
endif()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

# cpp-httplib (header-only, MIT)
include(FetchContent)
FetchContent_Declare(httplib
  GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
  GIT_TAG v0.22.0
  GIT_SHALLOW TRUE)
set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(httplib)

# cJSON di sistema (apt install libcjson-dev)
find_path(CJSON_INCLUDE_DIR cJSON.h PATH_SUFFIXES cjson REQUIRED)
find_library(CJSON_LIBRARY cjson REQUIRED)
find_package(Threads REQUIRED)

file(GLOB PROTO_SRC ${ROOT}/components/protocols/src/*.cpp)
file(GLOB HUB_SRC ${ROOT}/components/hub/src/*.cpp ${ROOT}/components/hub/src/drivers/*.cpp)

add_executable(lamp-hub
  ${PROTO_SRC} ${HUB_SRC}
  ${ROOT}/components/alexa/src/hue_core.cpp
  src/main.cpp src/log.cpp src/file_store.cpp src/settings.cpp src/sysinfo.cpp
  src/hci_radio.cpp src/web.cpp src/alexa_linux.cpp)

target_include_directories(lamp-hub PRIVATE
  compat
  ${ROOT}/components/protocols/include
  ${ROOT}/components/hub/include
  ${ROOT}/components/hub/src
  ${ROOT}/components/alexa/include
  ${CJSON_INCLUDE_DIR})
target_link_libraries(lamp-hub PRIVATE httplib::httplib ${CJSON_LIBRARY} Threads::Threads)
target_compile_options(lamp-hub PRIVATE -Wall -Wextra -Wno-unused-parameter)

install(TARGETS lamp-hub DESTINATION bin)
