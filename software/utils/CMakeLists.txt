cmake_minimum_required(VERSION 3.20)

# macOS: universal binary for macOS 11+ unless the user chose otherwise; must precede project().
# Tests build for the host architecture only.
if(CMAKE_HOST_APPLE AND NOT CMAKE_TOOLCHAIN_FILE AND NOT DIGMO_TESTS)
    if(NOT DEFINED CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "macOS architectures")
    endif()
    if(NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
    endif()
endif()

project(digmo C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(DIGMO_TESTS "Build the unit tests (with sanitizers)" OFF)

add_compile_options(-Wall -Wextra -Werror)
if(DIGMO_TESTS)
    add_compile_options(-g -fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# Portable sources (no OS dependencies); grows in later tasks.
add_library(digmo_core STATIC
    src/values.c
    src/stat_names.c
    src/ax25_fmt.c
    src/interrupt.c
    src/link.c
    src/boot_link.c
    src/device.c
    src/cmd_settings.c
    src/cmd_stats.c
    src/cmd_audio.c
    src/cmd_loopback.c
    src/cmd_diag.c
    src/cmd_monitor.c
    src/cmd_flash.c
    src/cli.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/kiss/kiss.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/ax25/ax25_call.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/ax25/crc16.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/boot/boot_proto.c
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/boot/app_image.c
)
target_include_directories(digmo_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/kiss
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/ax25
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/diag
    ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/boot
)
target_link_libraries(digmo_core PUBLIC m)

if(DIGMO_TESTS)
    enable_testing()
    foreach(t values stat_names ax25_fmt cli)
        add_executable(test_${t} tests/test_${t}.c)
        target_link_libraries(test_${t} PRIVATE digmo_core)
        add_test(NAME ${t} COMMAND test_${t})
    endforeach()
    # Tests that talk to the simulated modem.
    add_library(fake_modem STATIC tests/fake_modem.c)
    target_link_libraries(fake_modem PUBLIC digmo_core)
    foreach(t link cmd_settings cmd_stats cmd_audio cmd_loopback cmd_monitor)
        add_executable(test_${t} tests/test_${t}.c)
        target_link_libraries(test_${t} PRIVATE fake_modem)
        add_test(NAME ${t} COMMAND test_${t})
    endforeach()
    # Tests that talk to the simulated bootloader.
    add_library(fake_boot STATIC tests/fake_boot.c
        ${CMAKE_CURRENT_SOURCE_DIR}/../../firmware/app/boot/boot_server.c)
    target_link_libraries(fake_boot PUBLIC digmo_core)
    add_executable(test_boot_link tests/test_boot_link.c)
    target_link_libraries(test_boot_link PRIVATE fake_boot)
    add_test(NAME boot_link COMMAND test_boot_link)
    add_executable(test_cmd_flash tests/test_cmd_flash.c)
    target_link_libraries(test_cmd_flash PRIVATE fake_boot fake_modem)
    add_test(NAME cmd_flash COMMAND test_cmd_flash)
endif()

if(NOT WIN32)
    if(APPLE)
        set(DIGMO_PORTS_SRC src/platform/posix/ports_macos.c) # IOKit
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(DIGMO_PORTS_SRC src/platform/posix/ports.c) # sysfs
    else()
        message(FATAL_ERROR "digmo: unsupported platform ${CMAKE_SYSTEM_NAME}")
    endif()
    add_library(digmo_posix STATIC
        src/platform/posix/serial.c
        src/platform/posix/plat.c
        src/platform/posix/port_pick.c
        ${DIGMO_PORTS_SRC}
    )
    target_include_directories(digmo_posix PUBLIC src/platform/posix)
    target_link_libraries(digmo_posix PUBLIC digmo_core)
    if(APPLE)
        target_link_libraries(digmo_posix PUBLIC "-framework IOKit" "-framework CoreFoundation")
    endif()

    add_executable(digmo src/main.c src/app.c)
    target_link_libraries(digmo PRIVATE digmo_core digmo_posix)
    if(NOT DIGMO_TESTS)
        target_compile_options(digmo PRIVATE -O2)
        if(NOT APPLE) # macOS has no static libc
            target_link_options(digmo PRIVATE -static)
        endif()
    endif()

    if(DIGMO_TESTS)
        # openpty: libutil on Linux, libSystem on macOS
        set(DIGMO_PTY_LIB "")
        if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
            set(DIGMO_PTY_LIB util)
        endif()
        add_executable(test_port_pick tests/test_port_pick.c)
        target_link_libraries(test_port_pick PRIVATE digmo_posix)
        add_test(NAME port_pick COMMAND test_port_pick)
        add_executable(test_posix_serial tests/test_posix_serial.c)
        target_link_libraries(test_posix_serial PRIVATE digmo_posix ${DIGMO_PTY_LIB})
        add_test(NAME posix_serial COMMAND test_posix_serial)
        add_executable(test_app_pty tests/test_app_pty.c src/app.c)
        target_link_libraries(test_app_pty PRIVATE digmo_posix ${DIGMO_PTY_LIB})
        add_test(NAME app_pty COMMAND test_app_pty)
    endif()
endif()

if(WIN32)
    add_library(digmo_win32 STATIC
        src/platform/win32/serial.c
        src/platform/win32/ports.c
        src/platform/win32/plat.c
    )
    target_link_libraries(digmo_win32 PUBLIC digmo_core setupapi)

    add_executable(digmo src/main.c src/app.c)
    target_compile_options(digmo PRIVATE -O2)
    target_link_libraries(digmo PRIVATE digmo_core digmo_win32)
    target_link_options(digmo PRIVATE -static)
endif()
