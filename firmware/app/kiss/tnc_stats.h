/*
 * Statistics records for the host (HAL-free): every counter of modem_task_stats and kiss_stats,
 * plus uptime and the input gain, as (id, u32) pairs with stable ids. A reset does not touch the
 * tasks' counters: it stores a baseline that later reads subtract (u32 wrap). Gauges (uptime,
 * input gain, CPU cycles, peak, stack headroom) are reported as they are.
 */
#ifndef TNC_STATS_H
#define TNC_STATS_H

#include <stddef.h>
#include <stdint.h>

#include "diag.h"
#include "io_task.h"
#include "kiss_hw.h"
#include "modem_task.h"
#include "tnc_stat_ids.h"

_Static_assert(TNC_STAT_COUNT - 1 <= KISS_HW_STATS_MAX, "GET_STATS buffer too small");

typedef struct {
    uint32_t base[TNC_STAT_COUNT];
} tnc_stats_t;

void tnc_stats_init(tnc_stats_t *t);

/* Stream all records in id order through emit (no intermediate array on the stack). */
/* diag == NULL: the safe mode and reset record ids read 0. */
void tnc_stats_each(const tnc_stats_t *t, const modem_task_stats_t *m, const kiss_stats_t *k,
                    const diag_store_t *diag, uint32_t uptime_s, uint8_t input_gain,
                    tnc_stat_emit_fn emit, void *emit_ctx);

/* Records in id order, at most max; returns the number written. */
size_t tnc_stats_collect(tnc_stats_t *t, const modem_task_stats_t *m, const kiss_stats_t *k,
                         const diag_store_t *diag, uint32_t uptime_s, uint8_t input_gain,
                         tnc_stat_t *out, size_t max);

/* Cumulative counters read 0 from now on. */
void tnc_stats_reset(tnc_stats_t *t, const modem_task_stats_t *m, const kiss_stats_t *k);

#endif /* TNC_STATS_H */
