#include "tnc_stats.h"

#include <stdbool.h>
#include <string.h>

static uint32_t stat_raw(unsigned id, const modem_task_stats_t *m, const kiss_stats_t *k,
                         const diag_store_t *d, uint32_t uptime_s, uint8_t input_gain)
{
    switch (id) {
    case TNC_STAT_UPTIME_S:             return uptime_s;
    case TNC_STAT_INPUT_GAIN:           return input_gain;
    case TNC_STAT_LOAD_BLOCKS:          return m->load.blocks;
    case TNC_STAT_LOAD_OVERRUNS:        return m->load.overruns;
    case TNC_STAT_LOAD_CYCLES_MAX:      return m->load.cycles_max;
    case TNC_STAT_LOAD_CYCLES_AVG:      return m->load.cycles_avg;
    case TNC_STAT_STAGE_BPF:            return m->stage_bpf;
    case TNC_STAT_STAGE_1200:           return m->stage_1200;
    case TNC_STAT_STAGE_300:            return m->stage_300;
    case TNC_STAT_STAGE_9600:           return m->stage_9600;
    case TNC_STAT_STAGE_M17:            return m->stage_m17;
    case TNC_STAT_CLIPPED:              return m->clipped;
    case TNC_STAT_PEAK:                 return m->peak;
    case TNC_STAT_RX_DROPPED:           return m->rx_dropped;
    case TNC_STAT_RX_DUPLICATES:        return m->rx_duplicates;
    case TNC_STAT_TX_FRAMES_SENT:       return m->tx.frames_sent;
    case TNC_STAT_TX_TIMEOUTS:          return m->tx.timeouts;
    case TNC_STAT_TX_BURSTS:            return m->tx.bursts;
    case TNC_STAT_TX_TONES:             return m->tx.tones;
    case TNC_STAT_TX_TONES_IGNORED:     return m->tx.tones_ignored;
    case TNC_STAT_TX_ENCODE_ERRORS:     return m->tx.encode_errors;
    case TNC_STAT_TX_CSMA_DEFERRALS:    return m->tx.csma_deferrals;
    case TNC_STAT_TX_UNDERRUNS:         return m->tx_underruns;
    case TNC_STAT_DAC_UNDERRUNS:        return m->dac_underruns;
    case TNC_STAT_RX_DURING_TX:         return m->rx_during_tx;
    case TNC_STAT_RX_GOOD_1200:         return m->rx_good[MODEM_SPEED_1200];
    case TNC_STAT_RX_GOOD_300:          return m->rx_good[MODEM_SPEED_300];
    case TNC_STAT_RX_GOOD_9600:         return m->rx_good[MODEM_SPEED_9600];
    case TNC_STAT_RX_GOOD_M17:          return m->rx_good[MODEM_SPEED_M17];
    case TNC_STAT_RX_BAD_1200:          return m->rx_bad[MODEM_SPEED_1200];
    case TNC_STAT_RX_BAD_300:           return m->rx_bad[MODEM_SPEED_300];
    case TNC_STAT_RX_BAD_9600:          return m->rx_bad[MODEM_SPEED_9600];
    case TNC_STAT_RX_BAD_M17:           return m->rx_bad[MODEM_SPEED_M17];
    case TNC_STAT_ADJUST_IGNORED:       return m->adjust_ignored;
    case TNC_STAT_ADJUST_SILENT:        return m->adjust_silent;
    case TNC_STAT_STACK_MODEM:          return m->stack_modem;
    case TNC_STAT_STACK_IO:             return m->stack_io;
    case TNC_STAT_STACK_IDLE:           return m->stack_idle;
    case TNC_STAT_LINK_SENT:            return k->link.sent;
    case TNC_STAT_LINK_DROP_UNCONFIGURED: return k->link.drop_unconfigured;
    case TNC_STAT_LINK_DROP_STALLED:    return k->link.drop_stalled;
    case TNC_STAT_LINK_DROP_BUSY:       return k->link.drop_busy;
    case TNC_STAT_LINK_STALLS:          return k->link.stalls;
    case TNC_STAT_HOST_DATA_FRAMES:     return k->host.data_frames;
    case TNC_STAT_HOST_PARAM_FRAMES:    return k->host.param_frames;
    case TNC_STAT_HOST_IGNORED:         return k->host.ignored;
    case TNC_STAT_HOST_HW_FRAMES:       return k->host.hw_frames;
    case TNC_STAT_HOST_TOO_LONG:        return k->host.too_long;
    case TNC_STAT_HOST_BAD_ESCAPE:      return k->host.bad_escape;
    case TNC_STAT_HOST_NO_VALUE:        return k->host.no_value;
    case TNC_STAT_FRAMES_QUEUED:        return k->frames_queued;
    case TNC_STAT_DROP_POOL_FULL:       return k->drop_pool_full;
    case TNC_STAT_HOST_BYTES_DROPPED:   return k->host_bytes_dropped;
    case TNC_STAT_TX_QUEUED:            return k->tx_queued;
    case TNC_STAT_TX_DROP_FULL:         return k->tx_drop_full;
    case TNC_STAT_HW_OPS:               return k->hw_ops;
    case TNC_STAT_HW_OPS_DROPPED:       return k->hw_ops_dropped;
    case TNC_STAT_HW_UNKNOWN:           return k->hw_unknown;
    case TNC_STAT_HW_SHORT:             return k->hw_short;
    case TNC_STAT_REPLY_DROPPED:        return k->reply_dropped;
    case TNC_STAT_SAVES:                return k->saves;
    case TNC_STAT_SAVE_ERRORS:          return k->save_errors;
    case TNC_STAT_DIGI_REPEATED:        return k->digi_repeated;
    case TNC_STAT_DIGI_DUPES:           return k->digi_dupes;
    case TNC_STAT_DIGI_DROP_FULL:       return k->digi_drop_full;
    case TNC_STAT_HOST_BYTES_IGNORED:   return k->host_bytes_ignored;
    case TNC_STAT_SAFE_REFUSED:         return k->safe_refused;
    case TNC_STAT_SAFE_MODE:            return d != NULL ? d->safe_mode : 0u;
    case TNC_STAT_BOOT_FAILS:           return d != NULL ? d->fails : 0u;
    case TNC_STAT_SAFE_RESETS:          return d != NULL ? d->safe_resets : 0u;
    case TNC_STAT_NORMAL_INFO:          return d != NULL ? diag_info_word(&d->normal) : 0u;
    case TNC_STAT_NORMAL_STAGES:        return d != NULL ? d->normal.stages : 0u;
    case TNC_STAT_NORMAL_PC:            return d != NULL ? d->normal.pc : 0u;
    case TNC_STAT_NORMAL_LR:            return d != NULL ? d->normal.lr : 0u;
    case TNC_STAT_NORMAL_CFSR:          return d != NULL ? d->normal.cfsr : 0u;
    case TNC_STAT_NORMAL_ADDR:          return d != NULL ? d->normal.addr : 0u;
    case TNC_STAT_SAFE_INFO:            return d != NULL ? diag_info_word(&d->safe) : 0u;
    case TNC_STAT_SAFE_STAGES:          return d != NULL ? d->safe.stages : 0u;
    case TNC_STAT_SAFE_PC:              return d != NULL ? d->safe.pc : 0u;
    case TNC_STAT_SAFE_LR:              return d != NULL ? d->safe.lr : 0u;
    case TNC_STAT_SAFE_CFSR:            return d != NULL ? d->safe.cfsr : 0u;
    case TNC_STAT_SAFE_ADDR:            return d != NULL ? d->safe.addr : 0u;
    case TNC_STAT_NORMAL_BLOCKS:        return d != NULL ? d->normal.blocks : 0u;
    case TNC_STAT_NORMAL_CYCLES_MAX:    return d != NULL ? d->normal.cycles_max : 0u;
    case TNC_STAT_NORMAL_CYCLES_LAST:   return d != NULL ? d->normal.cycles_last : 0u;
    case TNC_STAT_NORMAL_UPTIME_MS:     return d != NULL ? d->normal.uptime_ms : 0u;
    case TNC_STAT_BT_PRESENT:           return k->bt_present;
    case TNC_STAT_BT_CONNECTED:         return k->bt_connected;
    case TNC_STAT_BT_TX_SENT:           return k->bt_tx_sent;
    case TNC_STAT_BT_RX_BYTES:          return k->bt_rx_bytes;
    case TNC_STAT_BT_DROP_FULL:         return k->bt_drop_full;
    case TNC_STAT_BT_LINK_STALLS:       return k->bt_link_stalls;
    case TNC_STAT_BT_UART_ERRORS:       return k->bt_uart_errors;
    case TNC_STAT_RX_FX25_OK:           return m->rx_fx25_ok;
    case TNC_STAT_RX_FX25_ERR_BYTES:    return m->rx_fx25_err_bytes;
    case TNC_STAT_RX_FX25_BAD:          return m->rx_fx25_bad;
    case TNC_STAT_TX_FX25_SENT:         return m->tx.fx25_sent;
    case TNC_STAT_TX_FX25_FALLBACK:     return m->tx.fx25_fallback;
    default:                            return 0u;
    }
}

static bool gauge(unsigned id)
{
    switch (id) {
    case TNC_STAT_UPTIME_S:
    case TNC_STAT_INPUT_GAIN:
    case TNC_STAT_LOAD_CYCLES_MAX:
    case TNC_STAT_LOAD_CYCLES_AVG:
    case TNC_STAT_STAGE_BPF:
    case TNC_STAT_STAGE_1200:
    case TNC_STAT_STAGE_300:
    case TNC_STAT_STAGE_9600:
    case TNC_STAT_STAGE_M17:
    case TNC_STAT_PEAK:
    case TNC_STAT_STACK_MODEM:
    case TNC_STAT_STACK_IO:
    case TNC_STAT_STACK_IDLE:
    case TNC_STAT_SAFE_MODE:
    case TNC_STAT_BOOT_FAILS:
    case TNC_STAT_SAFE_RESETS:
    case TNC_STAT_NORMAL_INFO:
    case TNC_STAT_NORMAL_STAGES:
    case TNC_STAT_NORMAL_PC:
    case TNC_STAT_NORMAL_LR:
    case TNC_STAT_NORMAL_CFSR:
    case TNC_STAT_NORMAL_ADDR:
    case TNC_STAT_SAFE_INFO:
    case TNC_STAT_SAFE_STAGES:
    case TNC_STAT_SAFE_PC:
    case TNC_STAT_SAFE_LR:
    case TNC_STAT_SAFE_CFSR:
    case TNC_STAT_SAFE_ADDR:
    case TNC_STAT_NORMAL_BLOCKS:
    case TNC_STAT_NORMAL_CYCLES_MAX:
    case TNC_STAT_NORMAL_CYCLES_LAST:
    case TNC_STAT_NORMAL_UPTIME_MS:
    case TNC_STAT_BT_PRESENT:
    case TNC_STAT_BT_CONNECTED:
        return true;
    default:
        return false;
    }
}

void tnc_stats_init(tnc_stats_t *t)
{
    memset(t, 0, sizeof *t);
}

void tnc_stats_each(const tnc_stats_t *t, const modem_task_stats_t *m, const kiss_stats_t *k,
                    const diag_store_t *diag, uint32_t uptime_s, uint8_t input_gain,
                    tnc_stat_emit_fn emit, void *emit_ctx)
{
    for (unsigned id = 1; id < TNC_STAT_COUNT; id++) {
        uint32_t v = stat_raw(id, m, k, diag, uptime_s, input_gain);
        emit(emit_ctx, (uint8_t)id, gauge(id) ? v : v - t->base[id]);
    }
}

typedef struct {
    tnc_stat_t *out;
    size_t max;
    size_t n;
} collect_ctx_t;

static void collect_emit(void *ctx, uint8_t id, uint32_t value)
{
    collect_ctx_t *c = ctx;
    if (c->n < c->max) {
        c->out[c->n].id = id;
        c->out[c->n].value = value;
        c->n++;
    }
}

size_t tnc_stats_collect(tnc_stats_t *t, const modem_task_stats_t *m, const kiss_stats_t *k,
                         const diag_store_t *diag,
                         uint32_t uptime_s, uint8_t input_gain, tnc_stat_t *out, size_t max)
{
    collect_ctx_t c = { out, max, 0u };
    tnc_stats_each(t, m, k, diag, uptime_s, input_gain, collect_emit, &c);
    return c.n;
}

void tnc_stats_reset(tnc_stats_t *t, const modem_task_stats_t *m, const kiss_stats_t *k)
{
    t->base[0] = 0u;
    for (unsigned id = 1; id < TNC_STAT_COUNT; id++) {
        t->base[id] = stat_raw(id, m, k, NULL, 0, 0);
    }
}
