#include "io_task.h"

#include <string.h>

#include "FreeRTOS.h"
#include "cmsis_os.h"
#include "main.h"
#include "queue.h"
#include "task.h"

#include "ax25_call.h"
#include "app_boot.h"
#include "bm78_board.h"
#include "bm78_ctrl.h"
#include "board_key.h"
#include "board_led.h"
#include "board_serial.h"
#include "button.h"
#include "diag_board.h"
#include "digi.h"
#include "frame_pool.h"
#include "hdlc.h"
#include "rs.h"
#include "crc16.h"
#include "heartbeat.h"
#include "indicator.h"
#include "kiss_reply.h"
#include "modem_task.h"
#include "settings_flash.h"
#include "tnc_stats.h"
#include "uart_bt.h"
#include "usb_cdc.h"
#include "watchdog.h"

#define DUTY_MS               10u
#define DIGI_NO_CALL_FLASH_MS 2000u /* ERROR flash period: digi enabled, no callsign */
#define METER_OP_TOGGLE       3u    /* button long-press (no KISS reply) */
#define BOOT_RESET_DELAY_MS   100u  /* time for C7 / CA 02 00 / CA 03 reply to leave */

typedef enum {
    LINK_USB = 0,
    LINK_BT = 1,
    LINK_COUNT = 2
} io_link_id_t;

typedef struct {
    kiss_dec_t dec;
    kiss_link_t link;
    kiss_reply_t reply;
    uint8_t enc[KISS_ENC_MAX];          /* in flight until TX complete */
    uint8_t fifo[FRAME_POOL_MAX_SLOTS]; /* rx pool slot indices waiting for this link */
    uint8_t fifo_head;
    uint8_t fifo_count;
    uint32_t reply_lost;
} io_link_ctx_t;

extern osThreadId_t ioHandle; /* app_freertos.c */

kiss_stats_t kiss_stats;

static frame_slot_t rx_slots[FRAME_POOL_MAX_SLOTS];
static frame_pool_t pool;
static uint8_t rx_ref[FRAME_POOL_MAX_SLOTS]; /* io-private refcount per rx pool slot */
static StaticQueue_t rx_q_struct;
static uint8_t rx_q_storage[FRAME_POOL_MAX_SLOTS];
static QueueHandle_t rx_q;

static io_link_ctx_t links[LINK_COUNT];

/* Transmit FIFO (io -> modem): host data frames in their own small pool. */
#define TX_SLOTS 4u
static frame_slot_t tx_slots[TX_SLOTS];
static frame_pool_t tx_pool;
static StaticQueue_t tx_q_struct;
static uint8_t tx_q_storage[TX_SLOTS];
static QueueHandle_t tx_q;

/* SetHardware ops (io -> modem) and their results (modem -> io). */
#define OP_Q_LEN  4u
#define RES_Q_LEN 4u
#define RES_MAX   8u
typedef struct {
    uint8_t port;
    uint8_t src; /* io_link_id_t */
    uint8_t op;  /* kiss_hw_op_t */
    uint16_t arg;
} op_msg_t;
typedef struct {
    uint8_t port;
    uint8_t src; /* io_link_id_t */
    uint8_t res; /* kiss_hw_res_t */
    uint8_t len;
    uint8_t data[RES_MAX];
} res_msg_t;
static StaticQueue_t op_q_struct;
static uint8_t op_q_storage[OP_Q_LEN * sizeof(op_msg_t)];
static QueueHandle_t op_q;
static StaticQueue_t res_q_struct;
static uint8_t res_q_storage[RES_Q_LEN * sizeof(res_msg_t)];
static QueueHandle_t res_q;

/* Settings: io-owned working copy; modem task reads links[LINK_USB].dec.params and shared_hw. */
static tnc_settings_t settings;
static tnc_hw_t shared_hw;
static kiss_hw_t hw;
static tnc_stats_t stats;
static char serial[KISS_HW_SERIAL_LEN + 1u];

/* Software digipeater state (JP2 is ignored on both rev 2.0 and rev 3.0). */
static bool digi_call_set;
static bool digi_active;
static digi_t digi;
static button_t key_btn;

/* Bluetooth (BM78) runtime state. */
static bool bt_present;
static bool bt_connected;
static bm78_mode_t bt_mode = BM78_MODE_OFF;
static bool bt_has_activity;
static uint32_t bt_last_activity_ms;
static bool bt_off_pending;
static uint32_t bt_off_at;
static bool bridge_pending;
static uint8_t bridge_mode;
static uint32_t bridge_at;
static bool bridge_active;
static uint8_t bridge_usb_to_bt[128];
static size_t bridge_usb_to_bt_len;
static uint8_t bridge_bt_to_usb[128];
static size_t bridge_bt_to_usb_len;

/* Bootloader transition. */
static bool boot_pending;
static uint32_t boot_at;

/* Requesting link during kiss_hw_request dispatch. */
static uint8_t active_req_src = (uint8_t)LINK_USB;

/* Written only by the modem task. */
static volatile uint32_t frames_queued;
static volatile uint32_t fx25_ok_cnt, fx25_err_cnt, fx25_bad_cnt;

/* Async FX.25 RS decoding queue (modem -> io): keeps 0.5-4.7 ms RS work out of 1 ms DSP.
 * With 2 slots (1 in-flight), redundant copies from extra slicers arriving while the first
 * is queued/decoding are dropped without wasting CPU. */
#define FX25_Q_LEN 2u
typedef struct {
    uint8_t cw[RS_MAX_N];
    uint8_t n;
    uint8_t k;
    uint8_t nroots;
} fx25_job_t;
static fx25_job_t fx25_jobs[FX25_Q_LEN];
static volatile uint8_t fx25_head, fx25_tail;
static rs_scratch_t fx25_scratch;
static hdlc_rx_t fx25_hdlc;

#define FX25_DEDUP_N 8u
typedef struct {
    uint32_t tick_ms;
    uint16_t len;
    uint16_t fcs;
} fx25_recent_t;
static fx25_recent_t fx25_recent[FX25_DEDUP_N];
static uint8_t fx25_recent_next;

static uint32_t fx25_dedup_ms(void)
{
    uint8_t mt = shared_hw.modem_type;
    if (mt == TNC_MODEM_300) {
        return 3500u;
    }
    if (mt == TNC_MODEM_9600) {
        return 300u;
    }
    return 1200u;
}

static bool fx25_seen_recently(const uint8_t *frame, size_t len, uint32_t now, bool record_only)
{
    uint16_t fcs = crc16_fcs(frame, len);
    uint32_t win = fx25_dedup_ms();
    if (!record_only) {
        for (unsigned i = 0u; i < FX25_DEDUP_N; i++) {
            const fx25_recent_t *e = &fx25_recent[i];
            if (e->len == len && e->fcs == fcs && (uint32_t)(now - e->tick_ms) <= win) {
                return true;
            }
        }
    }
    fx25_recent_t *e = &fx25_recent[fx25_recent_next];
    fx25_recent_next = (uint8_t)((fx25_recent_next + 1u) % FX25_DEDUP_N);
    e->tick_ms = now;
    e->len = (uint16_t)len;
    e->fcs = fcs;
    return false;
}

static uint32_t fx25_now_ms;
static void on_fx25_hdlc_frame(void *ctx, const uint8_t *frame, size_t len, bool fcs_ok)
{
    (void)ctx;
    if (!fcs_ok || len > KISS_MAX_DATA) {
        return;
    }
    if (!fx25_seen_recently(frame, len, fx25_now_ms, false)) {
        io_task_post_frame(0u, frame, len, true);
    }
}

bool io_task_post_fx25(const uint8_t *cw, uint8_t n, uint8_t k, uint8_t nroots)
{
    if (cw == NULL || n == 0u || n > RS_MAX_N || k >= n) {
        return false;
    }
    uint8_t h = fx25_head;
    uint8_t next = (uint8_t)((h + 1u) % FX25_Q_LEN);
    if (next == fx25_tail) {
        return false;
    }
    memcpy(fx25_jobs[h].cw, cw, n);
    fx25_jobs[h].n = n;
    fx25_jobs[h].k = k;
    fx25_jobs[h].nroots = nroots;
    __DMB();
    fx25_head = next;
    if (ioHandle != NULL) {
        xTaskNotifyGive((TaskHandle_t)ioHandle);
    }
    return true;
}

void io_task_get_fx25_stats(uint32_t *ok, uint32_t *err_bytes, uint32_t *bad)
{
    *ok = fx25_ok_cnt;
    *err_bytes = fx25_err_cnt;
    *bad = fx25_bad_cnt;
}

static void drain_fx25_jobs(uint32_t now)
{
    while (fx25_tail != fx25_head) {
        uint8_t t = fx25_tail;
        fx25_job_t *j = &fx25_jobs[t];
        int errs = rs_decode(j->cw, j->n, j->nroots, &fx25_scratch);
        if (errs < 0) {
            fx25_bad_cnt++;
        } else {
            fx25_ok_cnt++;
            fx25_err_cnt += (uint32_t)errs;
            fx25_now_ms = now;
            hdlc_rx_init(&fx25_hdlc, on_fx25_hdlc_frame, NULL);
            for (size_t i = 0u; i < j->k; i++) {
                for (int b = 0; b < 8; b++) {
                    hdlc_rx_bit(&fx25_hdlc, (j->cw[i] >> b) & 1);
                }
            }
        }
        __DMB();
        fx25_tail = (uint8_t)((t + 1u) % FX25_Q_LEN);
    }
}
static volatile uint32_t drop_pool_full;

/* Written only by the io task. */
static uint32_t tx_queued;
static uint32_t tx_drop_full;
static uint32_t hw_ops;
static uint32_t saves;
static uint32_t save_errors;
static uint32_t digi_repeated;
static uint32_t digi_drop_full;
static uint32_t host_bytes_ignored;
static uint32_t safe_refused;

static void update_stats(void);

static void recompute_digi_active(void)
{
    digi_call_set = ax25_call_is_set(&settings.hw.digi_call);
    bool want = !diag_safe_mode() && settings.hw.digi_enable != 0u && digi_call_set;
    if (want && !digi_active) {
        digi_init(&digi, &settings.hw.digi_call);
    }
    digi_active = want;
    hw.digi_jumper = digi_active;
}

static void on_digi_changed(void *ctx)
{
    (void)ctx;
    recompute_digi_active();
}

static void on_bt_set_enable(void *ctx, bool enable)
{
    (void)ctx;
    if (!bt_present) {
        return;
    }
    if (enable) {
        bt_off_pending = false;
        if (bt_mode != BM78_MODE_APP && !bridge_active) {
            bt_mode = BM78_MODE_APP;
            bm78_board_set_mode(BM78_MODE_APP, ioHandle);
            kiss_link_reinit(&links[LINK_BT].link);
            kiss_dec_resync(&links[LINK_BT].dec);
            bt_connected = bm78_board_status_connected();
        }
    } else {
        /* Delay power-off so CA 02 00 flushes even when requested over Bluetooth. */
        bt_off_pending = true;
        bt_off_at = (uint32_t)xTaskGetTickCount() + BOOT_RESET_DELAY_MS;
    }
}

static bool on_bt_bridge(void *ctx, uint8_t mode, uint8_t src)
{
    (void)ctx;
    if (!bt_present || src != (uint8_t)LINK_USB || !bm78_bridge_mode_valid(mode)) {
        return false;
    }
    bridge_pending = true;
    bridge_mode = mode;
    bridge_at = (uint32_t)xTaskGetTickCount() + BOOT_RESET_DELAY_MS;
    return true;
}

static bool queue_tx(uint8_t port, const uint8_t *data, size_t len)
{
    int s = frame_pool_get(&tx_pool);
    if (s < 0) {
        return false;
    }
    frame_slot_t *slot = frame_pool_slot(&tx_pool, (unsigned)s);
    memcpy(slot->data, data, len);
    slot->len = (uint16_t)len;
    slot->port = port;
    uint8_t idx = (uint8_t)s;
    if (xQueueSend(tx_q, &idx, 0) != pdPASS) {
        (void)frame_pool_put(&tx_pool, idx);
        return false;
    }
    return true;
}

static void on_host_data(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    (void)ctx;
    if (digi_active) {
        /* In digipeater mode, KISS data frames are dropped while SetHardware remains open. */
        host_bytes_ignored += (uint32_t)len;
        return;
    }
    if (diag_safe_mode()) {
        safe_refused++;
        return;
    }
    if (queue_tx(port, data, len)) {
        tx_queued++;
    } else {
        tx_drop_full++;
    }
}

static void digi_offer(const frame_slot_t *slot, uint32_t now)
{
    if (!digi_active || modem_task_meter_active() || !slot->fcs_ok) {
        return;
    }
    int s = frame_pool_get(&tx_pool);
    frame_slot_t *txs = s >= 0 ? frame_pool_slot(&tx_pool, (unsigned)s) : NULL;
    size_t n = 0u;
    if (!digi_process(&digi, slot->data, slot->len, now,
                      txs != NULL ? txs->data : NULL, KISS_MAX_DATA, &n)) {
        if (s >= 0) {
            (void)frame_pool_put(&tx_pool, (unsigned)s);
        }
        return;
    }
    if (txs == NULL) {
        digi_drop_full++;
        return;
    }
    txs->len = (uint16_t)n;
    txs->port = 0u;
    uint8_t idx = (uint8_t)s;
    if (xQueueSend(tx_q, &idx, 0) != pdPASS) {
        (void)frame_pool_put(&tx_pool, idx);
        digi_drop_full++;
        return;
    }
    digi_repeated++;
}

static void publish_settings(void)
{
    taskENTER_CRITICAL();
    for (unsigned l = 0; l < LINK_COUNT; l++) {
        for (unsigned p = 0; p < KISS_PORTS; p++) {
            links[l].dec.params[p] = settings.kiss[p];
        }
    }
    shared_hw = settings.hw;
    taskEXIT_CRITICAL();
}

static void pull_params_from(uint8_t src)
{
    if (src >= (uint8_t)LINK_COUNT) {
        src = (uint8_t)LINK_USB;
    }
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        settings.kiss[p] = links[src].dec.params[p];
    }
}

static void on_host_hw_common(uint8_t src, uint8_t port, const uint8_t *data, size_t len)
{
    pull_params_from(src);
    active_req_src = src;
    hw.req_src = src;
    hw.reply = &links[src].reply;
    hw.bt_present = bt_present;
    hw.bt_connected = bt_connected;
    hw.bt_mode = (uint8_t)bt_mode;
    kiss_hw_request(&hw, port, data, len);
    publish_settings();
}

static void on_host_hw_usb(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    (void)ctx;
    on_host_hw_common((uint8_t)LINK_USB, port, data, len);
}

static void on_host_hw_bt(void *ctx, uint8_t port, const uint8_t *data, size_t len)
{
    (void)ctx;
    on_host_hw_common((uint8_t)LINK_BT, port, data, len);
}

static bool hw_op(void *ctx, uint8_t port, kiss_hw_op_t op, uint16_t arg)
{
    (void)ctx;
    if (diag_safe_mode()) {
        safe_refused++;
        return true;
    }
    const op_msg_t m = { port, active_req_src, (uint8_t)op, arg };
    if (xQueueSend(op_q, &m, 0) != pdPASS) {
        return false;
    }
    hw_ops++;
    return true;
}

static uint32_t uptime_s(void)
{
    return (uint32_t)xTaskGetTickCount() / configTICK_RATE_HZ;
}

static void hw_stats(void *ctx, tnc_stat_emit_fn emit, void *emit_ctx)
{
    (void)ctx;
    update_stats();
    tnc_stats_each(&stats, &modem_task_stats, &kiss_stats, diag_board_store(),
                   uptime_s(), settings.hw.input_gain, emit, emit_ctx);
}

static void hw_stats_reset(void *ctx)
{
    (void)ctx;
    update_stats();
    tnc_stats_reset(&stats, &modem_task_stats, &kiss_stats);
}

static void hw_enter_boot(void *ctx)
{
    (void)ctx;
    boot_pending = true;
    boot_at = (uint32_t)xTaskGetTickCount() + BOOT_RESET_DELAY_MS;
}

void io_task_init(void)
{
    frame_pool_init(&pool, rx_slots, FRAME_POOL_MAX_SLOTS);
    memset(rx_ref, 0, sizeof rx_ref);
    rx_q = xQueueCreateStatic(FRAME_POOL_MAX_SLOTS, sizeof(uint8_t), rx_q_storage, &rx_q_struct);
    frame_pool_init(&tx_pool, tx_slots, TX_SLOTS);
    tx_q = xQueueCreateStatic(TX_SLOTS, sizeof(uint8_t), tx_q_storage, &tx_q_struct);
    op_q = xQueueCreateStatic(OP_Q_LEN, sizeof(op_msg_t), op_q_storage, &op_q_struct);
    res_q = xQueueCreateStatic(RES_Q_LEN, sizeof(res_msg_t), res_q_storage, &res_q_struct);
    if (rx_q == NULL || tx_q == NULL || op_q == NULL || res_q == NULL) {
        Error_Handler();
    }

    kiss_dec_init(&links[LINK_USB].dec, on_host_data, NULL);
    kiss_dec_set_hw(&links[LINK_USB].dec, on_host_hw_usb, NULL);
    kiss_link_init(&links[LINK_USB].link);
    kiss_reply_init(&links[LINK_USB].reply);

    kiss_dec_init(&links[LINK_BT].dec, on_host_data, NULL);
    kiss_dec_set_hw(&links[LINK_BT].dec, on_host_hw_bt, NULL);
    kiss_link_init(&links[LINK_BT].link);
    kiss_reply_init(&links[LINK_BT].reply);

    (void)settings_flash_load(&settings);
    publish_settings();

    board_key_init();
    button_init(&key_btn, board_key_pressed());

    board_serial(serial);
    tnc_stats_init(&stats);
    kiss_hw_init(&hw);
    hw.set = &settings;
    hw.reply = &links[LINK_USB].reply;
    hw.op = hw_op;
    hw.stats = hw_stats;
    hw.stats_reset = hw_stats_reset;
    hw.enter_boot = hw_enter_boot;
    hw.digi_changed = on_digi_changed;
    hw.bt_set_enable = on_bt_set_enable;
    hw.bt_bridge = on_bt_bridge;
    hw.ctx = NULL;
    hw.serial = serial;

    recompute_digi_active();
}

void io_task_get_params(kiss_params_t out[KISS_PORTS])
{
    taskENTER_CRITICAL();
    for (unsigned p = 0; p < KISS_PORTS; p++) {
        out[p] = links[LINK_USB].dec.params[p];
    }
    taskEXIT_CRITICAL();
}

void io_task_get_hw(tnc_hw_t *out)
{
    taskENTER_CRITICAL();
    *out = shared_hw;
    taskEXIT_CRITICAL();
}

bool io_task_tx_peek(uint8_t *port, const uint8_t **data, size_t *len)
{
    uint8_t idx;
    if (xQueuePeek(tx_q, &idx, 0) != pdPASS) {
        return false;
    }
    const frame_slot_t *slot = frame_pool_slot(&tx_pool, idx);
    *port = slot->port;
    *data = slot->data;
    *len = slot->len;
    return true;
}

void io_task_tx_pop(void)
{
    uint8_t idx;
    if (xQueueReceive(tx_q, &idx, 0) == pdPASS) {
        (void)frame_pool_put(&tx_pool, idx);
    }
}

bool io_task_take_op(uint8_t *port, uint8_t *src, kiss_hw_op_t *op, uint16_t *arg)
{
    op_msg_t m;
    if (xQueueReceive(op_q, &m, 0) != pdPASS) {
        return false;
    }
    *port = m.port;
    *src = m.src;
    *op = (kiss_hw_op_t)m.op;
    *arg = m.arg;
    return true;
}

bool io_task_post_op_result(uint8_t port, uint8_t src, kiss_hw_res_t res, const uint8_t *data,
                            size_t len)
{
    res_msg_t m = { port, src, (uint8_t)res, 0u, { 0 } };
    if (len > RES_MAX) {
        return false;
    }
    m.len = (uint8_t)len;
    memcpy(m.data, data, len);
    if (xQueueSend(res_q, &m, 0) != pdPASS) {
        return false;
    }
    xTaskNotifyGive((TaskHandle_t)ioHandle);
    return true;
}

void io_task_post_frame(uint8_t port, const uint8_t *frame, size_t len, bool fcs_ok)
{
    if (len > KISS_MAX_DATA) {
        drop_pool_full++;
        return;
    }
    int s = frame_pool_get(&pool);
    if (s < 0) {
        drop_pool_full++;
        return;
    }
    frame_slot_t *slot = frame_pool_slot(&pool, (unsigned)s);
    memcpy(slot->data, frame, len);
    slot->len = (uint16_t)len;
    slot->port = port;
    slot->fcs_ok = fcs_ok;
    uint8_t idx = (uint8_t)s;
    if (xQueueSend(rx_q, &idx, 0) != pdPASS) {
        (void)frame_pool_put(&pool, idx);
        drop_pool_full++;
        return;
    }
    frames_queued++;
    xTaskNotifyGive((TaskHandle_t)ioHandle);
}

static void rx_release(uint8_t idx)
{
    if (rx_ref[idx] > 0u) {
        rx_ref[idx]--;
        if (rx_ref[idx] == 0u) {
            (void)frame_pool_put(&pool, idx);
        }
    }
}

static void drain_results(void)
{
    res_msg_t m;
    while (xQueueReceive(res_q, &m, 0) == pdPASS) {
        uint8_t src = m.src < (uint8_t)LINK_COUNT ? m.src : (uint8_t)LINK_USB;
        if (m.res == (uint8_t)KISS_HW_RES_SAVE && m.len == 1u) {
            if (m.data[0] != 0u) {
                saves++;
            } else {
                save_errors++;
            }
        }
        pull_params_from(src);
        active_req_src = src;
        hw.reply = &links[src].reply;
        kiss_hw_result(&hw, m.port, (kiss_hw_res_t)m.res, m.data, m.len);
        publish_settings();
    }
}

static uint32_t reply_frames(const kiss_reply_t *r)
{
    uint32_t fends = 0;
    for (size_t i = 0; i < r->len; i++) {
        if (r->buf[i] == KISS_FEND) {
            fends++;
        }
    }
    return fends / 2u;
}

static bool link_configured(io_link_id_t id)
{
    if (id == LINK_USB) {
        return usb_cdc_configured();
    }
    return bt_present && bt_mode == BM78_MODE_APP && bt_connected;
}

static bool link_tx_busy(io_link_id_t id)
{
    return id == LINK_USB ? usb_cdc_tx_busy() : uart_bt_tx_busy();
}

static bool link_write(io_link_id_t id, uint8_t *buf, size_t len)
{
    if (id == LINK_USB) {
        return usb_cdc_write(buf, (uint16_t)len);
    }
    bool ok = uart_bt_write(buf, len);
    if (ok) {
        bt_has_activity = true;
        bt_last_activity_ms = (uint32_t)xTaskGetTickCount();
    }
    return ok;
}

static bool send_reply(io_link_id_t id, uint32_t now)
{
    io_link_ctx_t *lc = &links[id];
    if (lc->reply.len == 0u) {
        return true;
    }
    kiss_link_action_t act = kiss_link_offer(&lc->link, link_configured(id), link_tx_busy(id), now);
    if (act == KISS_LINK_WAIT) {
        return false;
    }
    if (act == KISS_LINK_SEND) {
        memcpy(lc->enc, lc->reply.buf, lc->reply.len);
        bool ok = link_write(id, lc->enc, lc->reply.len);
        kiss_link_tx_result(&lc->link, ok, now);
        if (!ok) {
            lc->reply_lost += reply_frames(&lc->reply);
        }
    } else {
        lc->reply_lost += reply_frames(&lc->reply);
    }
    kiss_reply_clear(&lc->reply);
    return true;
}

static void take_rx_frames(uint32_t now)
{
    uint8_t idx;
    while (xQueueReceive(rx_q, &idx, 0) == pdPASS) {
        const frame_slot_t *sl = frame_pool_slot(&pool, idx);
        if (sl->fcs_ok) {
            (void)fx25_seen_recently(sl->data, sl->len, now, true);
        }
        digi_offer(frame_pool_slot(&pool, idx), now);
        rx_ref[idx] = 0u;
        for (unsigned l = 0; l < LINK_COUNT; l++) {
            io_link_ctx_t *lc = &links[l];
            if (l == (unsigned)LINK_BT && !link_configured(LINK_BT)) {
                continue;
            }
            if (lc->fifo_count < FRAME_POOL_MAX_SLOTS) {
                lc->fifo[(lc->fifo_head + lc->fifo_count) % FRAME_POOL_MAX_SLOTS] = idx;
                lc->fifo_count++;
                rx_ref[idx]++;
            }
        }
        if (rx_ref[idx] == 0u) {
            (void)frame_pool_put(&pool, idx);
        }
    }
}

static void send_frames(io_link_id_t id, uint32_t now)
{
    io_link_ctx_t *lc = &links[id];
    if (!send_reply(id, now)) {
        return;
    }
    while (lc->fifo_count > 0u) {
        kiss_link_action_t act =
            kiss_link_offer(&lc->link, link_configured(id), link_tx_busy(id), now);
        if (act == KISS_LINK_WAIT) {
            break;
        }
        uint8_t idx = lc->fifo[lc->fifo_head];
        lc->fifo_head = (uint8_t)((lc->fifo_head + 1u) % FRAME_POOL_MAX_SLOTS);
        lc->fifo_count--;
        const frame_slot_t *slot = frame_pool_slot(&pool, idx);
        if (act == KISS_LINK_SEND) {
            size_t n = kiss_encode(slot->port, slot->data, slot->len, lc->enc, sizeof lc->enc);
            rx_release(idx);
            kiss_link_tx_result(&lc->link, n > 0u && link_write(id, lc->enc, n), now);
        } else {
            rx_release(idx);
        }
    }
}

static void run_bridge_step(void)
{
    /* Drain radio RX queue so modem_task never fills the pool while bridged. */
    uint8_t idx;
    while (xQueueReceive(rx_q, &idx, 0) == pdPASS) {
        (void)frame_pool_put(&pool, idx);
    }
    /* USB -> UART */
    if (bridge_usb_to_bt_len == 0u) {
        bridge_usb_to_bt_len = usb_cdc_read(bridge_usb_to_bt, sizeof bridge_usb_to_bt);
        usb_cdc_rx_resume();
    }
    if (bridge_usb_to_bt_len > 0u && !uart_bt_tx_busy()) {
        if (uart_bt_write(bridge_usb_to_bt, bridge_usb_to_bt_len)) {
            bridge_usb_to_bt_len = 0u;
        }
    }
    /* UART -> USB */
    if (bridge_bt_to_usb_len == 0u) {
        bridge_bt_to_usb_len = uart_bt_read(bridge_bt_to_usb, sizeof bridge_bt_to_usb);
    }
    if (bridge_bt_to_usb_len > 0u && usb_cdc_configured() && !usb_cdc_tx_busy()) {
        if (usb_cdc_write(bridge_bt_to_usb, (uint16_t)bridge_bt_to_usb_len)) {
            bridge_bt_to_usb_len = 0u;
        }
    }
}

static void update_stats(void)
{
    kiss_stats.link = links[LINK_USB].link.stats;
    kiss_stats.host = links[LINK_USB].dec.stats;
    kiss_stats.frames_queued = frames_queued;
    kiss_stats.drop_pool_full = drop_pool_full;
    kiss_stats.host_bytes_dropped = usb_cdc_rx_dropped();
    kiss_stats.tx_queued = tx_queued;
    kiss_stats.tx_drop_full = tx_drop_full;
    kiss_stats.hw_ops = hw_ops;
    kiss_stats.hw_ops_dropped = hw.ops_dropped;
    kiss_stats.hw_unknown = hw.unknown;
    kiss_stats.hw_short = hw.short_req;
    kiss_stats.reply_dropped = links[LINK_USB].reply.dropped + links[LINK_USB].reply_lost +
                               links[LINK_BT].reply.dropped + links[LINK_BT].reply_lost;
    kiss_stats.saves = saves;
    kiss_stats.save_errors = save_errors;
    kiss_stats.digi_repeated = digi_repeated;
    kiss_stats.digi_dupes = digi.stats.dupes;
    kiss_stats.digi_drop_full = digi_drop_full;
    kiss_stats.host_bytes_ignored = host_bytes_ignored;
    kiss_stats.safe_refused = safe_refused;
    kiss_stats.bt_present = bt_present ? 1u : 0u;
    kiss_stats.bt_connected = bt_connected ? 1u : 0u;
    kiss_stats.bt_tx_sent = links[LINK_BT].link.stats.sent;
    kiss_stats.bt_rx_bytes = uart_bt_rx_bytes();
    kiss_stats.bt_drop_full = uart_bt_rx_dropped();
    kiss_stats.bt_link_stalls = links[LINK_BT].link.stats.stalls;
    kiss_stats.bt_uart_errors = uart_bt_errors();
}

void io_task_run(void)
{
    uint8_t buf[64];
    uint32_t seen_usb_init = usb_cdc_init_count();
    uint32_t seen_usb_tx = usb_cdc_tx_complete_count();
    uint32_t seen_bt_tx = 0u;
    TickType_t last_duty = xTaskGetTickCount();
    TickType_t last_flash = last_duty;
    bool stable = diag_safe_mode();
    bool boot_cleared = false;

    /* Boot-time BM78 auto-detection (safe on rev 2.0 boards without BM78). */
    bt_present = !diag_safe_mode() && bm78_board_probe();
    bm78_board_led_init(bt_present);
    if (bt_present) {
        if (settings.hw.bt_enable != 0u) {
            bt_mode = BM78_MODE_APP;
            uart_bt_init(ioHandle, true);
            bt_connected = bm78_board_status_connected();
        } else {
            bt_mode = BM78_MODE_OFF;
            bm78_board_set_mode(BM78_MODE_OFF, ioHandle);
            bt_connected = false;
        }
    } else {
        bt_mode = BM78_MODE_OFF;
        bt_connected = false;
    }

    if (settings.hw.digi_enable != 0u && !digi_call_set) {
        ind_frame(false);
    }

    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(DUTY_MS));
        uint32_t now = (uint32_t)xTaskGetTickCount();

        uint32_t c = usb_cdc_init_count();
        if (c != seen_usb_init) {
            seen_usb_init = c;
            seen_usb_tx = usb_cdc_tx_complete_count();
            kiss_link_reinit(&links[LINK_USB].link);
            usb_cdc_rx_flush();
            kiss_dec_resync(&links[LINK_USB].dec);
        }
        c = usb_cdc_tx_complete_count();
        if (c != seen_usb_tx) {
            seen_usb_tx = c;
            kiss_link_tx_complete(&links[LINK_USB].link);
        }
        c = uart_bt_tx_complete_count();
        if (c != seen_bt_tx) {
            seen_bt_tx = c;
            kiss_link_tx_complete(&links[LINK_BT].link);
        }

        if (bridge_active) {
            run_bridge_step();
        } else {
            size_t n;
            while ((n = usb_cdc_read(buf, sizeof buf)) > 0u) {
                kiss_dec_feed(&links[LINK_USB].dec, buf, n);
            }
            usb_cdc_rx_resume();

            if (bt_present && bt_mode == BM78_MODE_APP) {
                while ((n = uart_bt_read(buf, sizeof buf)) > 0u) {
                    bt_has_activity = true;
                    bt_last_activity_ms = now;
                    kiss_dec_feed(&links[LINK_BT].dec, buf, n);
                }
            }

            drain_results();
            take_rx_frames(now);
            drain_fx25_jobs(now);
            take_rx_frames(now);
            kiss_link_poll(&links[LINK_USB].link, now);
            send_frames(LINK_USB, now);
            if (bt_present && bt_mode == BM78_MODE_APP) {
                kiss_link_poll(&links[LINK_BT].link, now);
                send_frames(LINK_BT, now);
            }
        }

        if (bt_off_pending && (int32_t)(now - bt_off_at) >= 0) {
            bt_off_pending = false;
            bt_mode = BM78_MODE_OFF;
            bt_connected = false;
            bm78_board_set_mode(BM78_MODE_OFF, ioHandle);
        }

        if (bridge_pending && (int32_t)(now - bridge_at) >= 0) {
            bridge_pending = false;
            bridge_active = true;
            bridge_usb_to_bt_len = 0u;
            bridge_bt_to_usb_len = 0u;
            bt_mode = (bm78_mode_t)bridge_mode;
            bm78_board_set_mode(bt_mode, ioHandle);
            uart_bt_rx_flush();
        }

        if ((TickType_t)(now - last_duty) >= pdMS_TO_TICKS(DUTY_MS)) {
            last_duty = now;
            ind_tick();
            wd_checkin(WD_IO);
            diag_board_note_uptime(HAL_GetTick());
            heartbeat_mode_t hb = diag_safe_mode() ? HEARTBEAT_SAFE :
                                  (modem_task_meter_active() ? HEARTBEAT_METER : HEARTBEAT_NORMAL);
            board_led_set(heartbeat_led_mode(HAL_GetTick(), hb));

            if (bt_present) {
                bt_connected = (bt_mode == BM78_MODE_APP) && bm78_board_status_connected();
                bm78_board_led_set(bm78_led_on(bt_present, bt_mode, bt_connected,
                                               now, bt_last_activity_ms, bt_has_activity));
            }

            if (!diag_safe_mode() && !bridge_active &&
                button_poll(&key_btn, board_key_pressed(), now)) {
                const op_msg_t m = { 0u, (uint8_t)LINK_USB, (uint8_t)KISS_HW_OP_METER,
                                     METER_OP_TOGGLE };
                (void)xQueueSend(op_q, &m, 0);
            }
            if (!boot_cleared && now >= DIAG_STABLE_MS) {
                boot_cleared = true;
                app_boot_clear_attempts();
            }
            if (!stable && now >= DIAG_STABLE_MS) {
                stable = true;
                diag_board_stable();
            }
            if (settings.hw.digi_enable != 0u && !digi_call_set &&
                (TickType_t)(now - last_flash) >= pdMS_TO_TICKS(DIGI_NO_CALL_FLASH_MS)) {
                last_flash = now;
                ind_frame(false);
            }
        }
        if (boot_pending && (int32_t)(now - boot_at) >= 0) {
            if (!stable) {
                diag_board_stable();
            }
            app_boot_enter_bootloader();
        }
        update_stats();
    }
}
