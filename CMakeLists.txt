cmake_minimum_required(VERSION 3.16)
project(insta360_air_usb VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

add_compile_options(-Wall -Wextra -Wpedantic)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
pkg_check_modules(TURBOJPEG REQUIRED IMPORTED_TARGET libturbojpeg)

set(DRIVER_SOURCES
    src/device.c
    src/control.c
    src/stream.c
    src/stitch.c
    src/v4l2_sink.c
)

# Static & Shared Library
add_library(insta360_air STATIC ${DRIVER_SOURCES})
target_include_directories(insta360_air
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)
target_link_libraries(insta360_air
    PUBLIC
        PkgConfig::LIBUSB
        PkgConfig::TURBOJPEG
        Threads::Threads
        m
)

# CLI Tool
add_executable(insta360-air-cli tools/insta360_air_cli.c)
target_link_libraries(insta360-air-cli PRIVATE insta360_air)

# Unit & Hardware Simulation Test Suite
enable_testing()
add_executable(test_driver tests/test_driver.c)
target_link_libraries(test_driver PRIVATE insta360_air)
add_test(NAME test_driver COMMAND test_driver)
