# Post-build guard for the reset record (app/board/diag_board.c): it must sit in a .noinit
# section that the startup code neither loads nor zeroes, i.e. NOBITS, above .bss (_ebss) and
# below the main stack (_estack - _Min_Stack_Size). The linker script (cmake/app.ld, derived
# from the CubeMX one) has no rule for .noinit, so this check, not the script, keeps the placement honest.
# Usage: cmake -DELF=<image.elf> -DNM=<nm> -DOBJDUMP=<objdump> [-DSYMBOL=diag_store] [-DMIN_VMA=<lowest allowed address>]
#        -P check_noinit.cmake
if(NOT SYMBOL)
    set(SYMBOL diag_store)
endif()

execute_process(COMMAND ${OBJDUMP} -h ${ELF} OUTPUT_VARIABLE headers RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "check_noinit: ${OBJDUMP} -h ${ELF} failed")
endif()
# "  N .noinit  SIZE  VMA  LMA  OFF  ALIGN" followed by a line of flags. With -fdata-sections
# and no linker rule, the output section keeps the input name: .noinit.<symbol>.
set(hex "[0-9a-fA-F]+")
if(NOT headers MATCHES
   "[ \t]\\.noinit(\\.${SYMBOL})?[ \t]+(${hex})[ \t]+(${hex})[^\n]*\n([^\n]*)")
    message(FATAL_ERROR "check_noinit: no .noinit section in ${ELF}: the reset record would be "
                        "zeroed at every boot")
endif()
set(sec_size "0x${CMAKE_MATCH_2}")
set(sec_vma "0x${CMAKE_MATCH_3}")
set(sec_flags "${CMAKE_MATCH_4}")
if(sec_flags MATCHES "CONTENTS")
    message(FATAL_ERROR "check_noinit: .noinit has CONTENTS (${sec_flags}): the startup code "
                        "would load it from flash at every boot")
endif()

execute_process(COMMAND ${NM} -S ${ELF} OUTPUT_VARIABLE syms RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "check_noinit: ${NM} -S ${ELF} failed")
endif()

# Symbol value (and size, when nm reports one).
function(sym_value name out_addr out_size)
    if(syms MATCHES "(^|\n)([0-9a-fA-F]+)[ \t]+([0-9a-fA-F]+)[ \t]+[a-zA-Z][ \t]+${name}(\n|$)")
        set(${out_addr} "0x${CMAKE_MATCH_2}" PARENT_SCOPE)
        set(${out_size} "0x${CMAKE_MATCH_3}" PARENT_SCOPE)
    elseif(syms MATCHES "(^|\n)([0-9a-fA-F]+)[ \t]+[a-zA-Z][ \t]+${name}(\n|$)")
        set(${out_addr} "0x${CMAKE_MATCH_2}" PARENT_SCOPE)
        set(${out_size} "0" PARENT_SCOPE)
    else()
        message(FATAL_ERROR "check_noinit: symbol ${name} not found in ${ELF}")
    endif()
endfunction()

sym_value(${SYMBOL} rec rec_size)
sym_value(_ebss ebss unused)
sym_value(_estack estack unused)
sym_value(_Min_Stack_Size min_stack unused)

# if() compares decimal integers only: convert, and keep hex copies for the messages.
foreach(v rec rec_size sec_vma sec_size ebss estack min_stack)
    math(EXPR ${v} "${${v}}")
endforeach()
math(EXPR rec_end "${rec} + ${rec_size}")
math(EXPR sec_end "${sec_vma} + ${sec_size}")
math(EXPR stack_low "${estack} - ${min_stack}")
foreach(v rec rec_end sec_vma sec_end ebss stack_low)
    math(EXPR ${v}_hex "${${v}}" OUTPUT_FORMAT HEXADECIMAL)
endforeach()

if(rec_size EQUAL 0)
    message(FATAL_ERROR "check_noinit: ${SYMBOL} has no size in ${NM} -S output")
endif()
if(rec LESS sec_vma OR rec_end GREATER sec_end)
    message(FATAL_ERROR "check_noinit: ${SYMBOL} [${rec_hex}, ${rec_end_hex}) is not "
                        "inside .noinit [${sec_vma_hex}, ${sec_end_hex})")
endif()
if(rec LESS ebss)
    message(FATAL_ERROR "check_noinit: ${SYMBOL} at ${rec_hex} is below _ebss "
                        "${ebss_hex}: the startup code zeroes it")
endif()
if(MIN_VMA)
    math(EXPR min_vma "${MIN_VMA}")
    if(rec LESS min_vma)
        message(FATAL_ERROR "check_noinit: ${SYMBOL} at ${rec_hex} is below MIN_VMA ${MIN_VMA}: it would overlap the bootloader RAM")
    endif()
endif()
if(rec_end GREATER stack_low)
    message(FATAL_ERROR "check_noinit: ${SYMBOL} ends at ${rec_end_hex}, above the main stack "
                        "bottom ${stack_low_hex} (_estack - _Min_Stack_Size)")
endif()
message(STATUS "check_noinit: ${SYMBOL} [${rec_hex}, ${rec_end_hex}) in NOBITS .noinit, "
               "_ebss ${ebss_hex}, stack bottom ${stack_low_hex}: OK")
