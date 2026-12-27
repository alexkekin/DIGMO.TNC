# Post-build guard: the image must stay below the settings pages (0x0801F000, the last 4 KB of
# the 128 KB flash), whatever the CubeMX linker script says.
# Usage: cmake -DBIN=<image.bin> -DMAX=<bytes> -P check_size.cmake
file(SIZE "${BIN}" size)
if(size GREATER MAX)
    message(FATAL_ERROR "${BIN} is ${size} bytes, more than ${MAX}: it would overwrite the settings pages")
endif()
message(STATUS "${BIN}: ${size} of ${MAX} bytes")
