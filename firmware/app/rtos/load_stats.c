#include "load_stats.h"

void load_stats_init(load_stats_t *s)
{
    s->blocks = 0;
    s->overruns = 0;
    s->cycles_max = 0;
    s->cycles_avg = 0;
}

void load_stats_avg(uint32_t *avg, uint32_t cycles, bool first)
{
    if (first) {
        *avg = cycles;
    } else {
        int32_t diff = (int32_t)(cycles - *avg);
        /* Round the step to nearest: plain truncation would stall up to 15 cycles short. */
        int32_t step = (diff + (diff >= 0 ? 8 : -8)) / 16;
        *avg = (uint32_t)((int32_t)*avg + step);
    }
}

void load_stats_block(load_stats_t *s, uint32_t notified, uint32_t cycles)
{
    if (notified > 1u) {
        s->overruns += notified - 1u;
    }
    load_stats_avg(&s->cycles_avg, cycles, s->blocks == 0u);
    if (cycles > s->cycles_max) {
        s->cycles_max = cycles;
    }
    s->blocks++;
}

uint32_t load_stats_new_blocks(uint32_t *last_seq, uint32_t seq)
{
    uint32_t n = seq - *last_seq;
    *last_seq = seq;
    return n;
}
