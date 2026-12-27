/* PC unit tests for app/modem/loopback (controller + stored frame, loop through modem_rx). */
#include "loopback.h"

#include "modem_rx.h"
#include "modem_tx.h"
#include "test_util.h"

#include <string.h>

#define FS  48000.0f
#define BLK 48u

static bool empty_peek(void *ctx, uint8_t *port, const uint8_t **data, size_t *len)
{
    (void)ctx; (void)port; (void)data; (void)len;
    return false;
}

static void empty_pop(void *ctx) { (void)ctx; }

static const modem_tx_src_t g_src = { empty_peek, empty_pop, NULL };

static modem_tx_t g_tx;
static modem_rx_t g_mrx;
static loopback_t g_lb;
static kiss_params_t g_par[KISS_PORTS] = { KISS_PARAMS_DEFAULT };
static unsigned g_consumed, g_forwarded;

static void on_frame(void *ctx, modem_speed_t speed, const uint8_t *frame, size_t len, bool fcs_ok)
{
    (void)ctx;
    if (loopback_on_frame(&g_lb, speed, frame, len, fcs_ok)) {
        g_consumed++;
    } else {
        g_forwarded++;
    }
}

static void setup_speed(modem_speed_t speed)
{
    static const modem_rx_cb_t cb = { on_frame, NULL, NULL };
    modem_tx_init(&g_tx, FS, speed, &g_src, 1u);
    modem_rx_init(&g_mrx, FS, speed, &cb);
    loopback_init(&g_lb, FS);
    g_consumed = g_forwarded = 0;
}

static void setup(void)
{
    setup_speed(MODEM_SPEED_1200);
}

/* One burst in the middle of the info field: 500 ms TXDELAY + ~170 bytes at 1200 baud. */
#ifndef BURST_LEN
#define BURST_LEN 60u
#endif
#define BURST_AT (24000u + 60000u)

typedef enum { MODE_CLEAN, MODE_SILENT, MODE_CORRUPT } mode_t_;

/* Run blocks until the run ends (or max_blocks); stop_after_blocks > 0 requests a stop then. */
static bool run(mode_t_ mode, unsigned max_blocks, unsigned stop_after_blocks,
                uint8_t res[LOOPBACK_RESULT_LEN])
{
    int16_t buf[BLK];
    uint32_t pos = 0; /* samples since the frame audio started */
    for (unsigned b = 0; b < max_blocks; b++) {
        if (stop_after_blocks && b == stop_after_blocks) {
            loopback_stop(&g_lb);
        }
        if (loopback_block(&g_lb, &g_tx, g_par, BLK, 0, res)) {
            return true;
        }
        if (!modem_tx_test_busy(&g_tx)) {
            pos = 0;
        }
        bool ptt = modem_tx_process(&g_tx, g_par, false, buf, BLK);
        CHECK(!ptt);
        for (unsigned i = 0; i < BLK; i++, pos++) {
            if (mode == MODE_SILENT) {
                buf[i] = 0;
            } else if (mode == MODE_CORRUPT && pos >= BURST_AT && pos < BURST_AT + BURST_LEN) {
                buf[i] = (int16_t)-buf[i];
            }
        }
        modem_rx_process(&g_mrx, buf, BLK);
    }
    return false;
}

static void check_res(const uint8_t *r, int st, int sent, int ok, int bad, int lost, int ov)
{
    CHECK_EQ_INT(r[0], st);
    CHECK_EQ_INT(r[1], sent);
    CHECK_EQ_INT(r[2], ok);
    CHECK_EQ_INT(r[3], bad);
    CHECK_EQ_INT(r[4], lost);
    CHECK_EQ_INT(r[5], ov);
}

static void test_frame_layout(void)
{
    static const uint8_t head[16] = { 0xA8, 0x8A, 0xA6, 0xA8, 0x40, 0x40, 0xE0, 0x88,
                                      0x92, 0x8E, 0x9A, 0x9E, 0x40, 0x61, 0x03, 0xF0 };
    CHECK_EQ_INT(LOOPBACK_FRAME_LEN, 338);
    CHECK(memcmp(loopback_frame, head, 16) == 0);
    for (int i = 0; i < 256; i++) {
        CHECK_EQ_INT(loopback_frame[16 + i], i);
    }
    for (int v = 0; v < 256; v++) {
        bool found = false;
        for (size_t i = 0; i < LOOPBACK_FRAME_LEN; i++) {
            found |= loopback_frame[i] == v;
        }
        CHECK(found);
    }
    for (size_t i = 272; i < 338; i++) {
        CHECK_EQ_INT(loopback_frame[i], 0xFF);
    }
}

static void test_run(modem_speed_t speed, uint8_t count, unsigned max_blocks)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup_speed(speed);
    CHECK(loopback_start(&g_lb, 0, count, 0));
    CHECK(loopback_active(&g_lb));
    CHECK_EQ_INT(loopback_port(&g_lb), 0);
    CHECK(run(MODE_CLEAN, max_blocks, 0, r));
    check_res(r, LOOPBACK_DONE, count, count, 0, 0, 0);
    CHECK(!loopback_active(&g_lb));
    CHECK_EQ_INT(g_forwarded, 0);
}

static void test_lost_when_silent(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup();
    CHECK(loopback_start(&g_lb, 0, 2, 0));
    CHECK(run(MODE_SILENT, 20000, 0, r));
    check_res(r, LOOPBACK_DONE, 2, 0, 0, 2, 0);
}

static void test_bad_when_corrupted(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup();
    CHECK(loopback_start(&g_lb, 0, 4, 0));
    CHECK(run(MODE_CORRUPT, 40000, 0, r));
    CHECK_EQ_INT(r[0], LOOPBACK_DONE);
    CHECK_EQ_INT(r[1], 4);
    CHECK_EQ_INT(r[2] + r[3] + r[4], r[1]);
    CHECK(r[3] >= 1);
}

/* Window of the first frame is open (phase TX): call loopback_block until the frame started. */
static void open_window(uint8_t count)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup();
    CHECK(loopback_start(&g_lb, 0, count, 0));
    CHECK(!loopback_block(&g_lb, &g_tx, g_par, BLK, 0, r));
}

static void test_duplicate_counts_once(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    open_window(1);
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, loopback_frame, LOOPBACK_FRAME_LEN, true));
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, loopback_frame, LOOPBACK_FRAME_LEN, true));
    CHECK(run(MODE_SILENT, 20000, 0, r));
    check_res(r, LOOPBACK_DONE, 1, 1, 0, 0, 0);
}

static void test_ok_wins_over_bad(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    uint8_t bad[LOOPBACK_FRAME_LEN];
    memcpy(bad, loopback_frame, sizeof bad);
    bad[100] ^= 1;
    open_window(1);
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, bad, sizeof bad, true));
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, loopback_frame, LOOPBACK_FRAME_LEN, true));
    CHECK(run(MODE_SILENT, 20000, 0, r));
    check_res(r, LOOPBACK_DONE, 1, 1, 0, 0, 0);
    /* bad only (wrong bytes, then bad FCS) -> bad 1 */
    open_window(1);
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, bad, sizeof bad, true));
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, loopback_frame, LOOPBACK_FRAME_LEN, false));
    CHECK(run(MODE_SILENT, 20000, 0, r));
    check_res(r, LOOPBACK_DONE, 1, 0, 1, 0, 0);
}

static void test_stop_mid_run(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup();
    CHECK(loopback_start(&g_lb, 0, 5, 0));
    CHECK(run(MODE_CLEAN, 20000, 30, r));
    check_res(r, LOOPBACK_STOPPED, 1, 1, 0, 0, 0);
    CHECK(!loopback_active(&g_lb));
}

static void test_stop_idle_noop(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup();
    loopback_stop(&g_lb);
    CHECK(!loopback_active(&g_lb));
    CHECK(!loopback_block(&g_lb, &g_tx, g_par, BLK, 0, r));
    CHECK(loopback_start(&g_lb, 0, 1, 0)); /* the stop did not stick */
    CHECK(run(MODE_CLEAN, 20000, 0, r));
    check_res(r, LOOPBACK_DONE, 1, 1, 0, 0, 0);
}

static void test_second_start_busy(void)
{
    setup();
    CHECK(!loopback_start(&g_lb, 1, 1, 0)); /* port >= KISS_PORTS rejected */
    CHECK(loopback_start(&g_lb, 0, 1, 0));
    CHECK(!loopback_start(&g_lb, 0, 1, 0));
    CHECK(!loopback_start(&g_lb, 1, 2, 0));
}

static void test_overruns(void)
{
    bool ended = false;
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    open_window(1);
    loopback_stop(&g_lb);
    for (unsigned i = 0; i < 20000; i++) {
        int16_t buf[BLK];
        if (loopback_block(&g_lb, &g_tx, g_par, BLK, 300, r)) {
            ended = true;
            break;
        }
        modem_tx_process(&g_tx, g_par, false, buf, BLK);
    }
    CHECK(ended);
    CHECK_EQ_INT(r[5], 255);
    /* the counter base is taken at start */
    ended = false;
    setup();
    CHECK(loopback_start(&g_lb, 0, 1, 10));
    for (unsigned i = 0; i < 20000; i++) {
        int16_t buf[BLK];
        if (loopback_block(&g_lb, &g_tx, g_par, BLK, 12, r)) {
            ended = true;
            break;
        }
        modem_tx_process(&g_tx, g_par, false, buf, BLK);
    }
    CHECK(ended);
    CHECK_EQ_INT(r[5], 2);
}

static void test_start_phase_consumed(void)
{
    uint8_t r[LOOPBACK_RESULT_LEN] = { 0 };
    setup();
    CHECK(loopback_start(&g_lb, 0, 1, 0)); /* still in PH_START before loopback_block */
    CHECK(loopback_on_frame(&g_lb, MODEM_SPEED_1200, loopback_frame, LOOPBACK_FRAME_LEN, true));
    CHECK(run(MODE_SILENT, 20000, 0, r));
    check_res(r, LOOPBACK_DONE, 1, 0, 0, 1, 0);
    /* not active: not consumed */
    CHECK(!loopback_on_frame(&g_lb, MODEM_SPEED_1200, loopback_frame, LOOPBACK_FRAME_LEN, true));
}

int main(void)
{
    test_frame_layout();
    test_run(MODEM_SPEED_1200, 3, 40000);
    test_run(MODEM_SPEED_300, 3, 60000);
    test_run(MODEM_SPEED_9600, 3, 20000);
    test_run(MODEM_SPEED_M17, 3, 20000);
    test_lost_when_silent();
    test_bad_when_corrupted();
    test_duplicate_counts_once();
    test_ok_wins_over_bad();
    test_stop_mid_run();
    test_stop_idle_noop();
    test_second_start_busy();
    test_overruns();
    test_start_phase_consumed();
    return test_summary("test_loopback");
}
