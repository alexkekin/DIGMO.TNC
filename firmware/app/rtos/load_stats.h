/*
 * Per-block load statistics (no HAL): blocks processed, blocks missed because the task was
 * late, and CPU cycles per block (worst and average). CPU % = cycles / cycles-per-block-period.
 */
#ifndef LOAD_STATS_H
#define LOAD_STATS_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t blocks;     /* blocks processed */
    uint32_t overruns;   /* blocks missed because the task was late */
    uint32_t cycles_max; /* worst block, CPU cycles */
    uint32_t cycles_avg; /* exponential average, weight 1/16; the first block sets it */
} load_stats_t;

void load_stats_init(load_stats_t *s);

/* notified: ulTaskNotifyTake() result (>= 1); notified - 1 blocks were missed. */
void load_stats_block(load_stats_t *s, uint32_t notified, uint32_t cycles);

/* Exponential average with weight 1/16, step rounded to nearest; first = set *avg to cycles.
 * The same average as cycles_avg (used for the per-stage profile too). */
void load_stats_avg(uint32_t *avg, uint32_t cycles, bool first);

/* Blocks completed since *last_seq according to the producer's block counter `seq` (wraps);
 * updates *last_seq. 0 means a stale wake-up (the newest block was already processed); n > 1
 * means n - 1 blocks were missed. Pass the result as `notified` to load_stats_block. */
uint32_t load_stats_new_blocks(uint32_t *last_seq, uint32_t seq);

#endif /* LOAD_STATS_H */
