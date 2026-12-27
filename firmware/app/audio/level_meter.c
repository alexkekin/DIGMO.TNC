#include "level_meter.h"

#include <string.h>

static void restart(level_meter_t *lm)
{
    lm->min = 0xFFFFu;
    lm->max = 0;
    lm->sum = 0;
    lm->count = 0;
    lm->blocks = 0;
}

void level_meter_init(level_meter_t *lm)
{
    memset(lm->out, 0, sizeof lm->out);
    restart(lm);
}

static void put(uint8_t *p, uint32_t code)
{
    uint16_t v = (uint16_t)(code << 4);
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

bool level_meter_block(level_meter_t *lm, const uint16_t *raw, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint16_t x = raw[i];
        if (x < lm->min) {
            lm->min = x;
        }
        if (x > lm->max) {
            lm->max = x;
        }
        lm->sum += x;
    }
    lm->count += (uint32_t)n;
    if (++lm->blocks < LEVEL_METER_BLOCKS) {
        return false;
    }
    if (lm->count > 0u) {
        put(&lm->out[0], (uint32_t)(lm->max - lm->min));
        put(&lm->out[2], (lm->sum + lm->count / 2u) / lm->count);
        put(&lm->out[4], lm->min);
        put(&lm->out[6], lm->max);
    }
    restart(lm);
    return true;
}
