# Combined image for the one-time ROM DFU flash: the bootloader .bin padded with 0xFF to 16 KB,
# followed by the application .bin (linked at 0x08004000), as .bin and as Intel HEX at 0x08000000.
# Usage: cmake -DBOOT=<boot.bin> -DAPP=<app.bin> -DOUT=<basename> -DOBJCOPY=<objcopy>
#        [-DSKIP_IF_NO_APP=ON] -P make_full.cmake
set(BOOT_SIZE 16384)

# SKIP_IF_NO_APP: called after the bootloader links, before the application was ever built.
if(SKIP_IF_NO_APP AND NOT EXISTS "${APP}")
    message(STATUS "make_full: ${APP} not built yet, ${OUT} skipped")
    return()
endif()

file(SIZE "${BOOT}" boot_size)
file(SIZE "${APP}" app_size)
if(boot_size GREATER BOOT_SIZE)
    message(FATAL_ERROR "make_full: ${BOOT} is ${boot_size} bytes, more than ${BOOT_SIZE}")
endif()
if(app_size EQUAL 0)
    message(FATAL_ERROR "make_full: ${APP} is empty")
endif()

# objcopy pads a raw binary (addresses from 0) up to BOOT_SIZE with 0xFF.
execute_process(COMMAND ${OBJCOPY} -I binary -O binary --gap-fill=0xFF --pad-to=${BOOT_SIZE}
                        "${BOOT}" "${OUT}_boot_padded.bin"
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "make_full: padding ${BOOT} failed")
endif()
execute_process(COMMAND ${CMAKE_COMMAND} -E cat "${OUT}_boot_padded.bin" "${APP}"
                OUTPUT_FILE "${OUT}.bin" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "make_full: writing ${OUT}.bin failed")
endif()
file(REMOVE "${OUT}_boot_padded.bin")

file(SIZE "${OUT}.bin" full_size)
math(EXPR want "${BOOT_SIZE} + ${app_size}")
if(NOT full_size EQUAL want)
    message(FATAL_ERROR "make_full: ${OUT}.bin is ${full_size} bytes, expected ${want}")
endif()

execute_process(COMMAND ${OBJCOPY} -I binary -O ihex --change-addresses 0x08000000
                        "${OUT}.bin" "${OUT}.hex"
                RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "make_full: writing ${OUT}.hex failed")
endif()
message(STATUS "make_full: ${OUT}.bin ${full_size} bytes = ${BOOT_SIZE} (bootloader ${boot_size}) + ${app_size} (application)")
