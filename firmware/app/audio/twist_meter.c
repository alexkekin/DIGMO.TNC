#include "twist_meter.h"

#include <math.h>
#include <string.h>

#define FULL_SCALE 32768.0

void twist_meter_start(twist_meter_t *t)
{
    memset(t, 0, sizeof *t);
}

void twist_meter_sample(twist_meter_t *t, float mark, float space, bool dcd)
{
    if (dcd) {
        t->blk_m += mark * mark;
        t->blk_s += space * space;
        t->blk_n++;
    }
}

static void put(uint8_t *p, double power)
{
    float db = 10.0f * log10f((float)(power / (FULL_SCALE * FULL_SCALE)));
    long q = lroundf(db * 256.0f);
    if (q < -32767) {
        q = -32767;
    } else if (q > 32767) {
        q = 32767;
    }
    uint16_t v = (uint16_t)(int16_t)q;
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

bool twist_meter_block(twist_meter_t *t, uint8_t out[4])
{
    /* float per block, double across blocks: keeps precision without a double add per sample */
    t->sum_m += t->blk_m;
    t->sum_s += t->blk_s;
    t->n += t->blk_n;
    t->blk_m = t->blk_s = 0.0f;
    t->blk_n = 0;
    if (++t->blocks < TWIST_METER_BLOCKS) {
        return false;
    }
    if (t->n == 0u || t->sum_m <= 0.0 || t->sum_s <= 0.0) {
        out[0] = 0x80u;
        out[1] = 0x00u;
        out[2] = 0x80u;
        out[3] = 0x00u;
    } else {
        put(&out[0], t->sum_m / t->n);
        put(&out[2], t->sum_s / t->n);
    }
    return true;
}
