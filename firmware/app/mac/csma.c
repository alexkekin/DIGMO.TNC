#include "csma.h"

#define BLOCKS_PER_SLOT_UNIT 10u /* 10 ms in 1 ms blocks */

void csma_init(csma_t *c, uint32_t seed)
{
    c->rng = seed != 0u ? seed : 0x2545F491u;
    c->slot_left = 0;
    c->deferrals = 0;
}

void csma_reset(csma_t *c)
{
    c->slot_left = 0;
}

static uint8_t rand_byte(csma_t *c)
{
    uint32_t x = c->rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    c->rng = x;
    return (uint8_t)(x >> 24);
}

bool csma_block(csma_t *c, const csma_params_t *p, bool dcd)
{
    if (p->full_duplex) {
        return true;
    }
    if (dcd) {
        c->slot_left = 0;
        return false;
    }
    if (c->slot_left > 0u) {
        c->slot_left--;
        if (c->slot_left > 0u) {
            return false;
        }
    }
    if (rand_byte(c) <= p->persist) {
        return true;
    }
    c->slot_left = (uint32_t)p->slot_time * BLOCKS_PER_SLOT_UNIT;
    c->deferrals++;
    return false;
}
