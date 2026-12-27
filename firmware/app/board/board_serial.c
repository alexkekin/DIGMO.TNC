#include "board_serial.h"

#include "main.h"

void board_serial(char out[25])
{
    static const char hex[] = "0123456789ABCDEF";
    const uint32_t w[3] = { HAL_GetUIDw0(), HAL_GetUIDw1(), HAL_GetUIDw2() };
    for (unsigned i = 0; i < 3u; i++) {
        for (unsigned d = 0; d < 8u; d++) {
            out[i * 8u + d] = hex[(w[i] >> (28u - 4u * d)) & 0xFu];
        }
    }
    out[24] = '\0';
}
