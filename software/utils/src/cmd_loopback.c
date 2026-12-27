#include "cmd_loopback.h"

#include "cmd_diag.h"
#include "device.h"
#include "digmo.h"
#include "interrupt.h"
#include "kiss_hw.h"

#define LB_FRAME_MS_1200 2734  /* longest stuffed frame (3281 bits) at 1200 baud */
#define LB_FRAME_MS_300  10937 /* the same at 300 baud */
#define LB_FRAME_MS_9600 342   /* the same at 9600 baud */
#define LB_FRAME_MS_M17  1000  /* 338 B AX.25 -> 14 M17 packet frames + LSF + preamble (~642 ms) */
#define LB_SETTLE_MS     5600  /* max TXDELAY and TXtail 2 x 2550 ms + 500 ms settle and margin */
#define LB_RESULT_LEN    8u    /* C6 01 + status, sent, ok, bad, lost, overruns */

enum { LB_FINISHED = 0, LB_STOPPED = 1, LB_BUSY = 2, LB_BAD_ARGS = KISS_HW_LOOPBACK_BAD_ARGS };

int cmd_loopback(link_t *l, const cmd_ctx_t *c, FILE *out, uint8_t mode, uint8_t count)
{
    link_frame_t f;
    const uint8_t qtype[] = {KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE};
    int st = link_request(l, 0, qtype, sizeof qtype, KISS_HW_EXTENDED, KISS_HW_EXT_GET_MODEM_TYPE,
                          &f, c->timeout_ms);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    const uint8_t mtype = f.len >= 3 ? f.data[2] : KISS_HW_MODEM_1200;
    const char *label = mtype == KISS_HW_MODEM_300
                            ? "300"
                            : (mtype == KISS_HW_MODEM_9600
                                   ? "9600"
                                   : (mtype == KISS_HW_MODEM_M17 ? "m17" : "1200"));
    const int frame_ms = mtype == KISS_HW_MODEM_300
                             ? LB_FRAME_MS_300
                             : (mtype == KISS_HW_MODEM_9600
                                    ? LB_FRAME_MS_9600
                                    : (mtype == KISS_HW_MODEM_M17 ? LB_FRAME_MS_M17
                                                                  : LB_FRAME_MS_1200));
    const int step_ms = frame_ms + LB_SETTLE_MS;
    int timeout = c->loopback_timeout_ms > 0 ? c->loopback_timeout_ms
                                             : (int)count * step_ms + 2000;
    const uint8_t start[] = {KISS_HW_LOOPBACK, KISS_HW_LOOPBACK_START, mode, count};

    st = link_send_hw(l, 0, start, sizeof start);
    if (st == LINK_OK) {
        st = link_wait_hw(l, 0, KISS_HW_LOOPBACK, KISS_HW_LOOPBACK_START, &f, timeout);
    }
    if (st == LINK_INTR) {
        /* stop request, then wait for the partial result; the flag is cleared so the wait
         * is not cut short at once and restored afterwards for the caller */
        const uint8_t stop[] = {KISS_HW_LOOPBACK, KISS_HW_LOOPBACK_STOP};
        digmo_interrupted = 0;
        st = link_send_hw(l, 0, stop, sizeof stop);
        if (st == LINK_OK) {
            st = link_wait_hw(l, 0, KISS_HW_LOOPBACK, KISS_HW_LOOPBACK_START, &f, step_ms);
        }
        digmo_interrupted = 1;
    }
    if (st == LINK_TIMEOUT && diag_safe_hint(l, c, out)) {
        return DIGMO_EXIT_TIMEOUT;
    }
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    if (f.len < LB_RESULT_LEN) {
        l->explained = true;
        fprintf(stderr, "digmo: short reply from the modem (loopback)\n");
        return DIGMO_EXIT_TIMEOUT;
    }
    const uint8_t *d = f.data;
    if (d[2] == LB_BUSY || d[2] == LB_BAD_ARGS) {
        l->explained = true;
        fprintf(out, d[2] == LB_BUSY ? "loopback rejected: modem busy\n"
                                     : "loopback rejected: bad arguments\n");
        return DIGMO_EXIT_TEST;
    }
    if (d[2] > LB_BAD_ARGS) {
        l->explained = true;
        fprintf(stderr, "digmo: unknown loopback status %u\n", (unsigned)d[2]);
        return DIGMO_EXIT_FIRMWARE;
    }
    fprintf(out, "loopback %s %s: sent %u, ok %u, bad %u, lost %u, overruns %u%s\n",
            label, mode == 0 ? "internal" : "pins", (unsigned)d[3],
            (unsigned)d[4], (unsigned)d[5], (unsigned)d[6], (unsigned)d[7],
            d[2] == LB_STOPPED ? " (stopped)" : "");
    return d[4] < d[3] || d[7] > 0 ? DIGMO_EXIT_TEST : DIGMO_EXIT_OK;
}
