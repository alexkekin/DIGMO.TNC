#include "modem_task.h"

#include <string.h>

#include "FreeRTOS.h"
#include "cmsis_os.h"
#include "main.h"
#include "task.h"

#include "adc_conv.h"
#include "audio_io.h"
#include "auto_gain.h"
#include "dac_conv.h"
#include "diag_board.h"
#include "indicator.h"
#include "io_task.h"
#include "level_meter.h"
#include "loopback.h"
#include "modem_rx.h"
#include "modem_tx.h"
#include "ptt.h"
#include "rx_meter.h"
#include "settings_flash.h"
#include "twist_meter.h"
#include "watchdog.h"

#define SAMPLE_RATE_HZ          48000.0f
#define STATS_EVERY             1000u   /* blocks = 1 s */
#define BLOCK_TIMEOUT_MS        10u
#define RX_METER_TIMEOUT_BLOCKS 300000u /* 5 minutes auto-exit */
#define METER_OP_TOGGLE         3u      /* button long-press (no KISS reply) */

extern osThreadId_t ioHandle; /* app_freertos.c */

modem_task_stats_t modem_task_stats;

static const modem_rx_cb_t rx_cb;
static modem_rx_t rx;
static modem_tx_t tx;
static adc_level_t level;
static int16_t block[AUDIO_BLOCK];
static int16_t tx_block[AUDIO_BLOCK];
static uint32_t last_seq;
static bool dcd_raw;  /* active speed's DCD, as reported by modem_rx */
static bool dcd_led;  /* what the DCD LED shows: dcd_raw outside the receive mute */
static bool ptt_on;

/* Hardware settings: the last copy applied (starts out of range, so the first block applies
 * every field) and the PGA step in use. */
static tnc_hw_t applied = {
    .input_gain = 0xFFu, .input_twist = INT8_MIN, .output_twist = 0xFFu, .ptt_channel = 0xFFu,
    .modem_type = TNC_MODEM_1200, .m17_can = 0xFFu, .m17_tx_invert = 0xFFu, .fx25_mode = 0xFFu
};

static modem_speed_t hw_speed(uint8_t modem_type)
{
    if (modem_type == TNC_MODEM_300) {
        return MODEM_SPEED_300;
    }
    if (modem_type == TNC_MODEM_9600) {
        return MODEM_SPEED_9600;
    }
    if (modem_type == TNC_MODEM_M17) {
        return MODEM_SPEED_M17;
    }
    return MODEM_SPEED_1200;
}

static audio_rx_source_t speed_rx_source(modem_speed_t sp)
{
    return (sp == MODEM_SPEED_9600 || sp == MODEM_SPEED_M17) ? AUDIO_RX_9600 : AUDIO_RX_1200_300;
}
static uint8_t pga_step;

/* SetHardware ops in progress. */
static level_meter_t lmeter;
static bool level_poll, level_stream;
static uint8_t level_port;
static uint8_t level_src;
static twist_meter_t tmeter;
static bool twist_on;
static uint8_t twist_port;
static uint8_t twist_src;
static auto_gain_t again;
static bool adjust_on;
static uint8_t adjust_port;
static uint8_t adjust_src;
static bool save_pending;
static uint8_t save_port;
static uint8_t save_src;

/* RX level setup mode (LED meter): single source of truth read lock-free by io_task. */
static rx_meter_t rmeter;
static volatile bool meter_on;
static uint32_t meter_left;

/* Loopback test and RX source switching:
 * pending_src: -1 none, or audio_rx_source_t to apply at the start of the next on-time even block.
 * lb_restore_pending: true when pending_src is restoring the normal RX path after an internal
 * loopback test (the held result goes out and the queue is released once the path is back). */
static loopback_t lb;
static int8_t pending_src = -1;
static bool lb_restore_pending;
static uint8_t lb_port;
static uint8_t lb_src;
static bool lb_internal;
static uint8_t lb_result[LOOPBACK_RESULT_LEN];

/* Results not yet accepted by the io task (queue full), retried every block; by kiss_hw_res_t
 * (level frames are not kept: the next window replaces them). */
typedef struct {
    bool pending;
    uint8_t port;
    uint8_t src;
    uint8_t len;
    uint8_t data[LOOPBACK_RESULT_LEN];
} unsent_t;
static unsent_t unsent[KISS_HW_RES_COUNT];

static void post_result(uint8_t port, uint8_t src, kiss_hw_res_t res, const uint8_t *data,
                        uint8_t len)
{
    unsent_t *u = &unsent[res];
    u->port = port;
    u->src = src;
    u->len = len;
    memcpy(u->data, data, len);
    u->pending = !io_task_post_op_result(port, src, res, data, len);
}

static void retry_results(void)
{
    for (unsigned r = 0; r < (unsigned)KISS_HW_RES_COUNT; r++) {
        unsent_t *u = &unsent[r];
        if (u->pending &&
            io_task_post_op_result(u->port, u->src, (kiss_hw_res_t)r, u->data, u->len)) {
            u->pending = false;
        }
    }
}

static void on_frame(void *ctx, modem_speed_t speed, const uint8_t *frame, size_t len,
                     bool fcs_ok)
{
    (void)ctx;
    if (loopback_on_frame(&lb, speed, frame, len, fcs_ok)) {
        return; /* a test is running: every frame is the test's */
    }
    if (modem_tx_rx_muted(&tx)) {
        modem_task_stats.rx_during_tx++; /* our own transmission or its echo */
        return;
    }
    if (fcs_ok) {
        modem_task_stats.rx_good[speed]++;
    } else {
        modem_task_stats.rx_bad[speed]++;
    }
    ind_frame(fcs_ok);
    if (fcs_ok || (applied.passall && frame != NULL && len > 0u)) {
        /* Frames decoded during RX level setup mode are never digipeated even if the mode exits
         * before io_task drains rx_q. All frames go out on KISS port 0. */
        io_task_post_frame(0u, frame, len, fcs_ok && !meter_on); /* never blocks */
    }
}

static void on_dcd(void *ctx, bool on)
{
    (void)ctx;
    dcd_raw = on;
}

static const modem_rx_cb_t rx_cb = { on_frame, on_dcd, NULL };

static void on_level(void *ctx, float mark, float space, bool dcd)
{
    (void)ctx;
    twist_meter_sample(&tmeter, mark, space, dcd);
}

static void on_bpf(void *ctx, const int16_t *samples, size_t n)
{
    (void)ctx;
    rx_meter_samples(&rmeter, samples, n);
}

bool modem_task_meter_active(void)
{
    return meter_on;
}

static bool meter_enter(void)
{
    uint8_t port;
    const uint8_t *data;
    size_t len;
    if (loopback_active(&lb) || pending_src >= 0 || !modem_tx_idle(&tx) || adjust_on ||
        io_task_tx_peek(&port, &data, &len)) {
        return false;
    }
    rx_meter_init(&rmeter);
    meter_left = RX_METER_TIMEOUT_BLOCKS;
    meter_on = true;
    modem_tx_hold(&tx, true);
    ind_override(true);
    modem_rx_set_bpf_hook(&rx, on_bpf, NULL);
    return true;
}

static void meter_leave(void)
{
    if (!meter_on) {
        return;
    }
    meter_on = false;
    modem_rx_set_bpf_hook(&rx, NULL, NULL);
    ind_override(false);
    modem_tx_hold(&tx, false);
}

static bool src_peek(void *ctx, uint8_t *port, const uint8_t **data, size_t *len)
{
    (void)ctx;
    return io_task_tx_peek(port, data, len);
}

static void src_pop(void *ctx)
{
    (void)ctx;
    io_task_tx_pop();
}

static void cycle_counter_on(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void on_fx25_raw(void *ctx, const uint8_t *cw, uint8_t n, uint8_t k, uint8_t nroots)
{
    (void)ctx;
    if (!modem_tx_rx_muted(&tx) && !loopback_active(&lb)) {
        (void)io_task_post_fx25(cw, n, k, nroots);
    }
}

static void update_slow_stats(void)
{
    modem_rx_stats_t rs;
    modem_rx_get_stats(&rx, &rs);
    modem_tx_get_stats(&tx, &modem_task_stats.tx);
    modem_task_stats.peak = adc_level_take_peak(&level);
    modem_task_stats.rx_dropped = rs.dropped;
    modem_task_stats.rx_duplicates = rs.duplicates;
    io_task_get_fx25_stats(&modem_task_stats.rx_fx25_ok, &modem_task_stats.rx_fx25_err_bytes,
                           &modem_task_stats.rx_fx25_bad);
    modem_task_stats.dac_underruns = audio_io_dac_underruns();
    modem_task_stats.stack_modem = (uint16_t)uxTaskGetStackHighWaterMark(NULL);
    modem_task_stats.stack_io = (uint16_t)uxTaskGetStackHighWaterMark((TaskHandle_t)ioHandle);
    modem_task_stats.stack_idle = (uint16_t)uxTaskGetStackHighWaterMark(xTaskGetIdleTaskHandle());
}

static void set_pga(uint8_t step)
{
    if (step != pga_step) {
        pga_step = step;
        audio_io_set_pga(step);
    }
}

/* Apply the fields of the hardware settings that changed since the last block. */
static void apply_hw(void)
{
    tnc_hw_t h;
    io_task_get_hw(&h);
    /* Live speed switch: deferred while transmitting, queued, loopback, meter or auto-adjust. */
    if (h.modem_type != applied.modem_type) {
        uint8_t qport;
        const uint8_t *qdata;
        size_t qlen;
        if (!loopback_active(&lb) && pending_src < 0 && modem_tx_idle(&tx) && !meter_on &&
            !adjust_on && !twist_on && !io_task_tx_peek(&qport, &qdata, &qlen)) {
            const modem_speed_t sp = hw_speed(h.modem_type);
            if (modem_tx_set_speed(&tx, sp)) {
                modem_rx_set_speed(&rx, sp);
                dcd_raw = false;
                applied.modem_type = h.modem_type;
                pending_src = (int8_t)speed_rx_source(sp);
            }
        }
    }
    /* auto gain owns the PGA while it runs and until the io side has its result */
    if (h.input_gain != applied.input_gain && !adjust_on && !unsent[KISS_HW_RES_ADJUST].pending) {
        pga_step = h.input_gain;
        audio_io_set_pga(h.input_gain);
        applied.input_gain = h.input_gain;
    }
    if (h.input_twist != applied.input_twist) {
        modem_rx_set_twist(&rx, h.input_twist);
        applied.input_twist = h.input_twist;
    }
    /* a loopback test forces full level, equal tones; the saved level is re-applied after it */
    if (!loopback_active(&lb) &&
        (h.output_gain != applied.output_gain || h.output_twist != applied.output_twist)) {
        modem_tx_set_output(&tx, h.output_gain, h.output_twist);
        applied.output_gain = h.output_gain;
        applied.output_twist = h.output_twist;
    }
    if (h.ptt_channel != applied.ptt_channel) {
        ptt_select(h.ptt_channel); /* while keyed: takes effect at the next key-up */
        applied.ptt_channel = h.ptt_channel;
    }
    if (h.m17_can != applied.m17_can || h.m17_tx_invert != applied.m17_tx_invert) {
        modem_rx_set_m17_can(&rx, h.m17_can);
        modem_tx_set_m17_cfg(&tx, h.m17_can, h.m17_tx_invert != 0u);
        applied.m17_can = h.m17_can;
        applied.m17_tx_invert = h.m17_tx_invert;
    }
    if (h.fx25_mode != applied.fx25_mode) {
        modem_tx_set_fx25(&tx, h.fx25_mode);
        applied.fx25_mode = h.fx25_mode;
    }
    applied.passall = h.passall;
}

static void start_loopback(uint8_t port, uint8_t src, uint16_t arg)
{
    /* pending_src >= 0: a path switch or previous loopback restore is still pending */
    if (loopback_active(&lb) || pending_src >= 0 || !modem_tx_idle(&tx) || adjust_on ||
        meter_on) {
        static const uint8_t busy[LOOPBACK_RESULT_LEN] = { LOOPBACK_BUSY, 0, 0, 0, 0, 0 };
        post_result(port, src, KISS_HW_RES_LOOPBACK, busy, LOOPBACK_RESULT_LEN);
        return;
    }
    if (!loopback_start(&lb, port, (uint8_t)(arg & 0xFFu), modem_task_stats.load.overruns)) {
        /* kiss_hw refuses these already; kept so that a start always gets a reply */
        static const uint8_t bad[LOOPBACK_RESULT_LEN] = { LOOPBACK_BAD_ARGS, 0, 0, 0, 0, 0 };
        post_result(port, src, KISS_HW_RES_LOOPBACK, bad, LOOPBACK_RESULT_LEN);
        return;
    }
    lb_port = port;
    lb_src = src;
    modem_tx_hold(&tx, true); /* PC frames wait until the test has ended */
    modem_tx_set_output(&tx, 255u, 50u);
    lb_internal = (arg >> 8) == LOOPBACK_INTERNAL;
    if (lb_internal) {
        pending_src = (int8_t)AUDIO_RX_LOOPBACK; /* receiver resets where the switch is applied */
    } else {
        modem_rx_reset(&rx); /* pins: nothing to switch */
        dcd_raw = false;
    }
}

/* Start of an on-time even block: apply the pending RX source switch. The receiver forgets
 * everything before the switch; after an internal loopback restore the held result goes out and
 * the queue is released. */
static void apply_pending_rx_source(void)
{
    const audio_rx_source_t src = (audio_rx_source_t)pending_src;
    const bool finish_lb = lb_restore_pending;
    pending_src = -1;
    lb_restore_pending = false;
    audio_io_set_rx_source(src);
    modem_rx_reset(&rx);
    dcd_raw = false;
    if (finish_lb) {
        lb_internal = false;
        modem_tx_hold(&tx, false);
        post_result(lb_port, lb_src, KISS_HW_RES_LOOPBACK, lb_result, LOOPBACK_RESULT_LEN);
    }
}

static void start_op(uint8_t port, uint8_t src, kiss_hw_op_t op, uint16_t arg)
{
    switch (op) {
    case KISS_HW_OP_TONE_MARK:
        modem_tx_tone(&tx, port, MODEM_TX_TONE_MARK);
        break;
    case KISS_HW_OP_TONE_SPACE:
        modem_tx_tone(&tx, port, MODEM_TX_TONE_SPACE);
        break;
    case KISS_HW_OP_TONE_BOTH:
        modem_tx_tone(&tx, port, MODEM_TX_TONE_ALT);
        break;
    case KISS_HW_OP_TONE_STOP:
        modem_tx_tone(&tx, port, MODEM_TX_TONE_STOP);
        break;
    case KISS_HW_OP_LEVEL_POLL:
        if (!level_poll && !level_stream) {
            level_meter_init(&lmeter);
        }
        level_poll = true;
        level_port = port;
        level_src = src;
        break;
    case KISS_HW_OP_LEVEL_STREAM:
        if (!level_poll && !level_stream) {
            level_meter_init(&lmeter);
        }
        level_stream = true;
        level_port = port;
        level_src = src;
        break;
    case KISS_HW_OP_LEVEL_STOP:
        level_stream = false;
        break;
    case KISS_HW_OP_TWIST_POLL:
        twist_meter_start(&tmeter);
        twist_on = true;
        twist_port = port;
        twist_src = src;
        modem_rx_set_level_hook(&rx, on_level, NULL);
        break;
    case KISS_HW_OP_ADJUST:
        if (ptt_on || adjust_on || loopback_active(&lb) || meter_on) { /* busy */
            modem_task_stats.adjust_ignored++;
        } else {
            auto_gain_start(&again, pga_step);
            adjust_on = true;
            adjust_port = port;
            adjust_src = src;
        }
        break;
    case KISS_HW_OP_RESET:
        modem_rx_reset(&rx); /* keeps statistics, twist and the twist meter hook */
        dcd_raw = false;
        break;
    case KISS_HW_OP_SAVE:
        save_pending = true; /* a newer SAVE keeps it pending */
        save_port = port;
        save_src = src;
        break;
    case KISS_HW_OP_LOOPBACK_START:
        start_loopback(port, src, arg);
        break;
    case KISS_HW_OP_LOOPBACK_STOP:
        loopback_stop(&lb); /* the frame in progress is counted, then the result goes out */
        break;
    case KISS_HW_OP_METER:
        if (arg == METER_OP_TOGGLE) {
            if (meter_on) {
                meter_leave();
            } else {
                (void)meter_enter();
            }
        } else if (arg == KISS_HW_METER_STOP) {
            meter_leave();
            const uint8_t r[2] = { KISS_HW_METER_STOP, KISS_HW_METER_OFF };
            post_result(port, src, KISS_HW_RES_METER, r, sizeof r);
        } else if (arg == KISS_HW_METER_START) {
            uint8_t st = KISS_HW_METER_BUSY;
            if (meter_on) {
                meter_left = RX_METER_TIMEOUT_BLOCKS;
                st = KISS_HW_METER_ON;
            } else if (meter_enter()) {
                st = KISS_HW_METER_ON;
            }
            const uint8_t r[2] = { KISS_HW_METER_START, st };
            post_result(port, src, KISS_HW_RES_METER, r, sizeof r);
        } else if (arg == KISS_HW_METER_GET) {
            const uint8_t r[2] = { KISS_HW_METER_GET,
                                   meter_on ? KISS_HW_METER_ON : KISS_HW_METER_OFF };
            post_result(port, src, KISS_HW_RES_METER, r, sizeof r);
        }
        break;
    }
}

static uint16_t block_peak(void)
{
    uint16_t p = 0;
    for (size_t i = 0; i < AUDIO_BLOCK; i++) {
        int32_t v = block[i] < 0 ? -(int32_t)block[i] : block[i];
        if ((uint32_t)v > p) {
            p = (uint16_t)v;
        }
    }
    return p;
}

/* Per-block work of the ops in progress; clipped describes this input block. */
static void run_ops(const uint16_t *raw, bool clipped, uint32_t n)
{
    if (meter_on) {
        rx_meter_zone_t z;
        if (rx_meter_block(&rmeter, block_peak(), clipped, &z)) {
            bool dcd_m, rx_m, err_m;
            rx_meter_leds(z, &dcd_m, &rx_m, &err_m);
            ind_override_leds(dcd_m, rx_m, err_m);
        }
        if (n >= meter_left) {
            meter_leave();
        } else {
            meter_left -= n;
        }
    }
    if ((level_poll || level_stream) && level_meter_block(&lmeter, raw, AUDIO_BLOCK)) {
        level_poll = false;
        (void)io_task_post_op_result(level_port, level_src, KISS_HW_RES_LEVEL, lmeter.out,
                                     sizeof lmeter.out);
    }
    if (twist_on) {
        uint8_t out[4];
        if (twist_meter_block(&tmeter, out)) {
            twist_on = false;
            modem_rx_set_level_hook(&rx, NULL, NULL);
            post_result(twist_port, twist_src, KISS_HW_RES_TWIST, out, (uint8_t)sizeof out);
        }
    }
    if (adjust_on) {
        if (ptt_on) { /* measures our own transmission: give up, keep the setting */
            adjust_on = false;
            set_pga(applied.input_gain);
            modem_task_stats.adjust_ignored++;
        } else {
            uint8_t step = pga_step;
            bool done = auto_gain_block(&again, block_peak(), clipped, &step);
            set_pga(step);
            if (done) {
                adjust_on = false;
                if (again.silent) {
                    modem_task_stats.adjust_silent++;
                }
                applied.input_gain = step; /* the io side stores it as the setting */
                post_result(adjust_port, adjust_src, KISS_HW_RES_ADJUST, &step, 1u);
            }
        }
    }
}

/* Deferred save: only when the channel and the transmitter are idle (the erase stalls the CPU
 * for ~20 ms; the missed blocks are counted as overruns). */
static void try_save(void)
{
    uint8_t port;
    const uint8_t *data;
    size_t len;
    if (!save_pending || ptt_on || dcd_raw || modem_tx_rx_muted(&tx) || loopback_active(&lb) ||
        pending_src >= 0 || meter_on || io_task_tx_peek(&port, &data, &len)) {
        return;
    }
    tnc_settings_t s;
    io_task_get_params(s.kiss);
    io_task_get_hw(&s.hw);
    save_pending = false;
    const uint8_t ok = settings_flash_save(&s) ? 1u : 0u;
    post_result(save_port, save_src, KISS_HW_RES_SAVE, &ok, 1u);
}

/* Transmit side of one block: ops, the state machine, the DAC half, PTT, LEDs. */
static void transmit_block(uint32_t seq, uint32_t n)
{
    kiss_params_t params[KISS_PORTS];
    uint8_t port, src;
    kiss_hw_op_t op;
    uint16_t arg;
    uint8_t out[LOOPBACK_RESULT_LEN];

    io_task_get_params(params);
    while (io_task_take_op(&port, &src, &op, &arg)) {
        start_op(port, src, op, arg);
    }
    /* the first frame waits until the internal path is switched */
    if (pending_src != (int8_t)AUDIO_RX_LOOPBACK &&
        loopback_block(&lb, &tx, params, n * AUDIO_BLOCK, modem_task_stats.load.overruns, out)) {
        /* the saved output level comes back now, before the queue can be released */
        tnc_hw_t h;
        io_task_get_hw(&h);
        modem_tx_set_output(&tx, h.output_gain, h.output_twist);
        applied.output_gain = h.output_gain;
        applied.output_twist = h.output_twist;
        if (lb_internal) {
            /* hold, reset and result wait for the restore: a queued PC frame must not key while
             * OPAMP1 still feeds the ADC */
            memcpy(lb_result, out, sizeof lb_result);
            pending_src = (int8_t)speed_rx_source(modem_rx_speed(&rx));
            lb_restore_pending = true;
        } else {
            modem_rx_reset(&rx);
            dcd_raw = false;
            modem_tx_hold(&tx, false);
            post_result(lb_port, lb_src, KISS_HW_RES_LOOPBACK, out, LOOPBACK_RESULT_LEN);
        }
    }
    bool ptt = modem_tx_process(&tx, params, dcd_raw, tx_block, AUDIO_BLOCK);
    dac_conv_block(tx_block, audio_io_dac_half(seq), AUDIO_BLOCK);
    if (ptt != ptt_on) {
        ptt_on = ptt;
        ptt_set(ptt);
    }
    if (modem_tx_take_timeout(&tx)) {
        ind_frame(false); /* ERROR LED */
    }
    bool led = dcd_raw && !modem_tx_rx_muted(&tx);
    if (led != dcd_led) {
        dcd_led = led;
        ind_dcd(led);
    }
}

/* Average cycles per block of the receiver stages: band-pass, 1200, 300, 9600, and M17 paths. */
static void note_stages(uint32_t rx_cycles, bool first)
{
    modem_rx_prof_t p;
    modem_rx_get_prof(&rx, &p);
    const modem_speed_t sp = modem_rx_speed(&rx);
    const uint32_t s1200 = (sp == MODEM_SPEED_1200) ? (rx_cycles - p.bpf) : 0u;
    const uint32_t s300 = (sp == MODEM_SPEED_300) ? rx_cycles : 0u;
    const uint32_t s9600 = (sp == MODEM_SPEED_9600) ? rx_cycles : 0u;
    const uint32_t sm17 = (sp == MODEM_SPEED_M17) ? rx_cycles : 0u;
    load_stats_avg(&modem_task_stats.stage_bpf, p.bpf, first);
    load_stats_avg(&modem_task_stats.stage_1200, s1200, first);
    load_stats_avg(&modem_task_stats.stage_300, s300, first);
    load_stats_avg(&modem_task_stats.stage_9600, s9600, first);
    load_stats_avg(&modem_task_stats.stage_m17, sm17, first);
}

static uint32_t dwt_clock(void)
{
    return DWT->CYCCNT;
}

void modem_task_run(void)
{
    static const modem_tx_src_t src = { src_peek, src_pop, NULL };
    bool first_block = true;

    cycle_counter_on();
    adc_level_init(&level);
    level_meter_init(&lmeter);
    loopback_init(&lb, SAMPLE_RATE_HZ);
    load_stats_init(&modem_task_stats.load);
    tnc_hw_t h0;
    io_task_get_hw(&h0);
    const modem_speed_t sp0 = hw_speed(h0.modem_type);
    applied.modem_type = h0.modem_type;
    modem_rx_init(&rx, SAMPLE_RATE_HZ, sp0, &rx_cb);
    modem_rx_set_fx25_raw_cb(&rx, on_fx25_raw, NULL);
    modem_rx_set_clock(&rx, dwt_clock); /* stage profile (instrumentation) */
    modem_tx_init(&tx, SAMPLE_RATE_HZ, sp0, &src, DWT->CYCCNT);
    audio_io_start(xTaskGetCurrentTaskHandle(), speed_rx_source(sp0)); /* the stored settings apply
                                                                         at the first block */

    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(BLOCK_TIMEOUT_MS)) == 0u) {
            /* No block for 10 ms: DMA stalled. Do not check in, so the IWDG resets the board. */
            continue;
        }
        /* Count blocks by the producer's counter, not by notifications: a half completing
         * between the wake-up and this read is then counted as a miss, never processed twice. */
        uint32_t seq = audio_io_block_seq();
        uint32_t n = load_stats_new_blocks(&last_seq, seq);
        if (n == 0u) {
            continue; /* stale wake-up: this block was already processed */
        }
        if (n > 1u && ptt_on) {
            modem_task_stats.tx_underruns += n - 1u; /* DAC halves replayed while keyed */
        }
        try_save(); /* start of a block: the stall costs the blocks after this one */
        uint32_t t0 = DWT->CYCCNT;
        if (n == 1u) { /* on time: a DAC/ADC restarted on an even block stays in step */
            audio_io_dac_recover(seq);
            if (pending_src >= 0 && (seq & 1u) == 0u) {
                apply_pending_rx_source();
            }
        }
        apply_hw();
        const uint16_t *raw = audio_io_block(seq);
        uint32_t clipped0 = level.clipped;
        adc_conv_block(raw, block, AUDIO_BLOCK, &level);
        uint32_t r0 = DWT->CYCCNT;
        modem_rx_process(&rx, block, AUDIO_BLOCK);
        uint32_t rx_cycles = DWT->CYCCNT - r0;
        run_ops(raw, level.clipped != clipped0, n);
        transmit_block(seq, n);
        retry_results(); /* last: the io task takes it before the next apply_hw */
        uint32_t cycles = DWT->CYCCNT - t0;
        note_stages(rx_cycles, modem_task_stats.load.blocks == 0u);
        load_stats_block(&modem_task_stats.load, n, cycles);
        diag_board_note_load(modem_task_stats.load.blocks, cycles); /* survives a reset */
        modem_task_stats.clipped = level.clipped;
        wd_checkin(WD_MODEM);
        if (first_block) {
            first_block = false;
            diag_board_stage(DIAG_STAGE_FIRST_BLOCK);
        }

        if (modem_task_stats.load.blocks % STATS_EVERY == 0u) {
            update_slow_stats();
        }

        /* Behind (a newer block is already waiting): this task would never block and the io task
         * and idle (watchdog refresh) would starve, so sleep until the next tick. Audio is lost
         * either way; this keeps USB, statistics and the watchdog alive under overload. */
        if (audio_io_block_seq() != seq) {
            vTaskDelay(1);
        }
    }
}
