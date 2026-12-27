#include "dac_conv.h"

void dac_conv_block(const int16_t *in, uint16_t *out, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        out[i] = (uint16_t)(((int32_t)in[i] + 32768) >> 4);
    }
}
