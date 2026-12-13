cmake_minimum_required(VERSION 3.16)
project(wifi_hunter_cam VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

add_library(wifi_hunter_core STATIC
    src/bands.c
    src/csi.c
    src/detector.c
    src/rf_sources.c
    src/camera.c
    src/image_io.c
)

target_include_directories(wifi_hunter_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(MSVC)
    target_compile_options(wifi_hunter_core PRIVATE /W4 /WX-)
    target_compile_definitions(wifi_hunter_core PUBLIC _CRT_SECURE_NO_WARNINGS)
    target_link_libraries(wifi_hunter_core PUBLIC ws2_32)
else()
    target_compile_options(wifi_hunter_core PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(wifi_hunter_core PUBLIC m)
endif()

add_executable(wifi-hunter src/main.c)
target_link_libraries(wifi-hunter PRIVATE wifi_hunter_core)

enable_testing()
add_executable(test_wifi_hunter tests/test_wifi_hunter.c)
target_link_libraries(test_wifi_hunter PRIVATE wifi_hunter_core)
add_test(NAME wifi_hunter_unit_tests COMMAND test_wifi_hunter)
