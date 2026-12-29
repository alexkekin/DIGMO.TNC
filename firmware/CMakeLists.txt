cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME digmo_tnc)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# The CubeMX linker script (regenerated) is replaced by cmake/app.ld: the application sits behind
# the bootloader at 0x08004000. Drop the -T and -Map that the toolchain file put into the flags.
string(REGEX REPLACE "-T \"[^\"]*\"" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
string(REGEX REPLACE "-Wl,-Map=[^ ]*" "" CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS}")
# A changed toolchain file (CubeMX) could spell them differently: then both targets would link
# with two scripts, so refuse to configure rather than build a wrong layout.
if(CMAKE_EXE_LINKER_FLAGS MATCHES "STM32G431xx_FLASH\\.ld" OR CMAKE_EXE_LINKER_FLAGS MATCHES "-Map")
    message(FATAL_ERROR "CMAKE_EXE_LINKER_FLAGS still has the CubeMX linker script or map file "
                        "after stripping: ${CMAKE_EXE_LINKER_FLAGS}")
endif()

# Debug at -O0 (124.9 KB) no longer fits the 108 KB application region behind the bootloader.
set(CMAKE_C_FLAGS_DEBUG "-Og -g3")

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user sources here
    app/lib/mem_fast.c
    app/ax25/crc16.c
    app/ax25/ax25_call.c
    app/ax25/digi.c
    app/modem/decim4.c
    app/modem/bpf_fir.c
    app/modem/hdlc.c
    app/modem/rs.c
    app/modem/fx25.c
    app/modem/afsk_sine.c
    app/modem/afsk_mod.c
    app/modem/afsk_demod.c
    app/modem/fsk9600_mod.c
    app/modem/fsk9600_demod.c
    app/modem/m17_fec.c
    app/modem/m17_bridge.c
    app/modem/m17_mod.c
    app/modem/m17_demod.c
    app/modem/modem_rx.c
    app/ui/indicator.c
    app/ui/heartbeat.c
    app/ui/button.c
    app/board/led.c
    app/board/board_led.c
    app/board/board_key.c
    app/board/diag_board.c
    app/board/ptt.c
    app/rtos/watchdog.c
    app/rtos/load_stats.c
    app/rtos/modem_task.c
    app/audio/adc_conv.c
    app/board/audio_io.c
    app/board/settings_flash.c
    app/board/board_serial.c
    app/board/digi_jumper.c
    app/board/usb_cdc.c
    app/kiss/kiss.c
    app/kiss/kiss_link.c
    app/kiss/tnc_settings.c
    app/kiss/settings_log.c
    app/kiss/kiss_reply.c
    app/kiss/kiss_hw.c
    app/kiss/tnc_stats.c
    app/rtos/frame_pool.c
    app/rtos/io_task.c
    app/mac/csma.c
    app/modem/modem_tx.c
    app/modem/loopback.c
    app/audio/dac_conv.c
    app/audio/level_meter.c
    app/audio/auto_gain.c
    app/audio/twist_meter.c
    app/audio/rx_meter.c
    app/diag/diag.c
    app/boot/app_image.c
    app/boot/boot_handoff.c
    app/board/app_boot.c
    app/board/uart_bt.c
    app/board/bm78_board.c
    app/bt/bm78_ctrl.c
)

# Signal processing runs every 1 ms in the modem task: build it for speed (-O3) in Release; the
# rest stays -Os. The flag comes after the configuration's -Os, so it wins. These files also use
# link-time optimization (-flto, only them: HAL, FreeRTOS and the rest are ordinary objects), so
# the per-sample calls between them (modem_rx -> afsk_demod -> agc / slicer -> hdlc) can be
# inlined across files; -fno-math-errno lets sqrtf stay a single VSQRT without the errno call.
set_source_files_properties(
    app/modem/decim4.c
    app/modem/hdlc.c
    app/modem/rs.c
    app/modem/fx25.c
    app/modem/afsk_sine.c
    app/modem/afsk_mod.c
    app/modem/afsk_demod.c
    app/modem/fsk9600_mod.c
    app/modem/fsk9600_demod.c
    app/modem/m17_fec.c
    app/modem/m17_bridge.c
    app/modem/m17_mod.c
    app/modem/m17_demod.c
    app/modem/modem_rx.c
    app/modem/modem_tx.c
    app/audio/adc_conv.c
    app/audio/dac_conv.c
    PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3;-flto;-fno-math-errno>")
# The LTO pass at link time compiles only the objects above; -O3 there is their level.
target_link_options(${CMAKE_PROJECT_NAME} PRIVATE "$<$<CONFIG:Release>:-flto;-O3>")
# The band-pass is called once per 16 samples and its hand-scheduled SMLALD loop ran 4 % slower at
# -O3 on the board (38002 vs ~36300 cycles per block): -O2, outside LTO.
set_source_files_properties(app/modem/bpf_fir.c PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-O2>")
# Word-wise memset/memcpy override newlib-nano's byte loops (app/lib/mem_fast.h). Outside LTO and with
# these flags the compiler cannot turn their loops back into memset/memcpy calls (recursion).
set_source_files_properties(app/lib/mem_fast.c PROPERTIES COMPILE_OPTIONS
    "-ffreestanding;-fno-builtin;-fno-tree-loop-distribute-patterns")

target_link_options(${CMAKE_PROJECT_NAME} PRIVATE
    -T${CMAKE_CURRENT_SOURCE_DIR}/cmake/app.ld
    -Wl,-Map=${CMAKE_PROJECT_NAME}.map)
set_property(TARGET ${CMAKE_PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/cmake/app.ld)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined include paths
    app/ax25
    app/modem
    app/ui
    app/board
    app/rtos
    app/audio
    app/kiss
    app/mac
    app/diag
    app/boot
    app/bt
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Fixed 48 kHz sample rate on hardware: use the flash half-table for bpf_fir (~930 B RAM, ~6 KB flash)
    BPF_FIR_FIXED_48K
)

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)

# Images for flashing (bootloader, STM32CubeProgrammer, DFU), plus size report. Order matters: the
# host tool app_desc fills the image descriptor (length, CRC-32) in the .bin, objcopy writes it
# back into the .elf, and the .hex is made from the patched .elf.
set(APP_DESC_TOOL ${CMAKE_CURRENT_BINARY_DIR}/${CMAKE_PROJECT_NAME}_app_desc)
add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_PROJECT_NAME}.bin
    COMMAND cc -O2 -Wall -Wextra -Werror -I ${CMAKE_CURRENT_SOURCE_DIR}/app/boot -o ${APP_DESC_TOOL}
            ${CMAKE_CURRENT_SOURCE_DIR}/cmake/app_desc.c ${CMAKE_CURRENT_SOURCE_DIR}/app/boot/app_image.c
    COMMAND ${APP_DESC_TOOL} ${CMAKE_PROJECT_NAME}.bin app_desc.bin
    COMMAND ${CMAKE_OBJCOPY} --update-section .app_desc=app_desc.bin $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${CMAKE_PROJECT_NAME}> ${CMAKE_PROJECT_NAME}.hex
    COMMAND ${APP_DESC_TOOL} --check ${CMAKE_PROJECT_NAME}.bin
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${CMAKE_PROJECT_NAME}>
    COMMAND ${CMAKE_COMMAND} -DBIN=${CMAKE_PROJECT_NAME}.bin -DMAX=110592 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_size.cmake
    COMMAND ${CMAKE_COMMAND} -DELF=$<TARGET_FILE:${CMAKE_PROJECT_NAME}> -DNM=${CMAKE_NM} -DOBJDUMP=${CMAKE_OBJDUMP} -DMIN_VMA=0x20003000 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_noinit.cmake
    COMMAND ${CMAKE_COMMAND} -DBOOT=digmo_boot.bin -DAPP=${CMAKE_PROJECT_NAME}.bin -DOUT=digmo_tnc_full
            -DOBJCOPY=${CMAKE_OBJCOPY} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_full.cmake
    COMMENT "Creating ${CMAKE_PROJECT_NAME}.hex and .bin with the image descriptor, and digmo_tnc_full"
)

# ---- Bootloader (0x08000000, 16 KB) --------------------------------------------------------
# Own sources, own USB glue (bootloader/usb) and its own copy of the HAL and USB middleware
# objects (compiled against bootloader/usb/usbd_conf.h, not the application's). No FreeRTOS, no
# IWDG. -Os in every configuration: the Debug build must fit the 16 KB too.
set(BOOT_HAL ${CMAKE_CURRENT_SOURCE_DIR}/Drivers/STM32G4xx_HAL_Driver/Src)
set(BOOT_USBLIB ${CMAKE_CURRENT_SOURCE_DIR}/Middlewares/ST/STM32_USB_Device_Library)
add_executable(digmo_boot
    bootloader/main.c
    bootloader/boot_flash.c
    bootloader/stm32g4xx_it.c
    bootloader/usb/usbd_conf.c
    bootloader/usb/usbd_desc.c
    bootloader/usb/usbd_cdc_if.c
    app/boot/app_image.c
    app/boot/boot_handoff.c
    app/boot/boot_proto.c
    app/boot/boot_server.c
    app/ax25/crc16.c
    Core/Src/system_stm32g4xx.c
    startup_stm32g431xx.s
    ${BOOT_HAL}/stm32g4xx_hal.c
    ${BOOT_HAL}/stm32g4xx_hal_cortex.c
    ${BOOT_HAL}/stm32g4xx_hal_rcc.c
    ${BOOT_HAL}/stm32g4xx_hal_rcc_ex.c
    ${BOOT_HAL}/stm32g4xx_hal_pwr_ex.c
    ${BOOT_HAL}/stm32g4xx_hal_gpio.c
    ${BOOT_HAL}/stm32g4xx_hal_flash.c
    ${BOOT_HAL}/stm32g4xx_hal_flash_ex.c
    ${BOOT_HAL}/stm32g4xx_hal_pcd.c
    ${BOOT_HAL}/stm32g4xx_hal_pcd_ex.c
    ${BOOT_HAL}/stm32g4xx_ll_usb.c
    ${BOOT_USBLIB}/Core/Src/usbd_core.c
    ${BOOT_USBLIB}/Core/Src/usbd_ctlreq.c
    ${BOOT_USBLIB}/Core/Src/usbd_ioreq.c
    ${BOOT_USBLIB}/Class/CDC/Src/usbd_cdc.c
)
target_include_directories(digmo_boot PRIVATE
    bootloader/usb
    bootloader
    app/boot
    app/ax25
    Core/Inc
    Drivers/STM32G4xx_HAL_Driver/Inc
    Drivers/STM32G4xx_HAL_Driver/Inc/Legacy
    ${BOOT_USBLIB}/Core/Inc
    ${BOOT_USBLIB}/Class/CDC/Inc
    Drivers/CMSIS/Device/ST/STM32G4xx/Include
    Drivers/CMSIS/Include
)
target_compile_definitions(digmo_boot PRIVATE USE_HAL_DRIVER STM32G431xx CRC16_SMALL $<$<CONFIG:Debug>:DEBUG>)
target_compile_options(digmo_boot PRIVATE $<$<COMPILE_LANGUAGE:C>:-Os>)
target_link_options(digmo_boot PRIVATE
    -T${CMAKE_CURRENT_SOURCE_DIR}/bootloader/boot.ld
    -Wl,-Map=digmo_boot.map)
set_property(TARGET digmo_boot APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/bootloader/boot.ld)
set_target_properties(digmo_boot PROPERTIES ADDITIONAL_CLEAN_FILES digmo_boot.map)
add_custom_command(TARGET digmo_boot POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:digmo_boot> digmo_boot.bin
    COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:digmo_boot> digmo_boot.hex
    COMMAND ${CMAKE_SIZE} $<TARGET_FILE:digmo_boot>
    COMMAND ${CMAKE_COMMAND} -DBIN=digmo_boot.bin -DMAX=16384 -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_size.cmake
    COMMAND ${CMAKE_COMMAND} -DBOOT=digmo_boot.bin -DAPP=${CMAKE_PROJECT_NAME}.bin -DOUT=digmo_tnc_full
            -DOBJCOPY=${CMAKE_OBJCOPY} -DSKIP_IF_NO_APP=ON -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_full.cmake
    COMMENT "Creating digmo_boot.bin and .hex"
)

# Combined image for the one-time ROM DFU flash (digmo_tnc_full.bin/.hex: bootloader padded with 0xFF
# to 16 KB, then the application at 0x08004000) is written by the post-build steps of both targets, so
# building either one, or all, leaves the three images consistent. The application waits for the
# bootloader: building only the application target still produces digmo_boot and the full image.
add_dependencies(${CMAKE_PROJECT_NAME} digmo_boot)
