/* Loopback test controller, see loopback.h. */
#include "loopback.h"

#include <string.h>

/* Info bytes 0..255 in order, then 66 x 0xFF: 16 + 256 + 66 = 338. */
#define B16(a) a, a + 1, a + 2, a + 3, a + 4, a + 5, a + 6, a + 7, a + 8, a + 9, a + 10, a + 11, \
               a + 12, a + 13, a + 14, a + 15
#define B64(a) B16(a), B16(a + 16), B16(a + 32), B16(a + 48)
#define FF8 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF

const uint8_t loopback_frame[LOOPBACK_FRAME_LEN] = {
    0xA8, 0x8A, 0xA6, 0xA8, 0x40, 0x40, 0xE0, /* TEST */
    0x88, 0x92, 0x8E, 0x9A, 0x9E, 0x40, 0x61, /* DIGMO, last address */
    0x03, 0xF0,                               /* UI, no layer 3 */
    B64(0), B64(64), B64(128), B64(192),
    FF8, FF8, FF8, FF8, FF8, FF8, FF8, FF8, 0xFF, 0xFF};

_Static_assert(sizeof loopback_frame == 338u, "test frame length");

enum { PH_START = 0, PH_TX = 1, PH_SETTLE = 2 };

void loopback_init(loopback_t *lb, float fs)
{
    memset(lb, 0, sizeof *lb);
    lb->settle_samples = (uint32_t)(fs * (float)MODEM_TX_RX_MUTE_MS / 1000.0f + 0.5f);
}

bool loopback_active(const loopback_t *lb)
{
    return lb->active;
}

uint8_t loopback_port(const loopback_t *lb)
{
    return lb->port;
}

bool loopback_start(loopback_t *lb, uint8_t port, uint8_t count, uint32_t overruns_now)
{
    if (lb->active || port >= KISS_PORTS || count == 0u) {
        return false;
    }
    uint32_t settle = lb->settle_samples;
    memset(lb, 0, sizeof *lb);
    lb->settle_samples = settle;
    lb->port = port;
    lb->count = count;
    lb->base_overruns = overruns_now;
    lb->phase = PH_START;
    lb->active = true;
    return true;
}

void loopback_stop(loopback_t *lb)
{
    if (lb->active) {
        lb->stopping = true;
    }
}

bool loopback_on_frame(loopback_t *lb, modem_speed_t speed, const uint8_t *frame, size_t len,
                       bool fcs_ok)
{
    (void)speed;
    if (!lb->active) {
        return false;
    }
    if (lb->phase == PH_START) {
        return true;
    }
    if (fcs_ok && len == LOOPBACK_FRAME_LEN && memcmp(frame, loopback_frame, len) == 0) {
        lb->got_ok = true;
    } else {
        lb->got_cand = true;
    }
    return true;
}

bool loopback_block(loopback_t *lb, modem_tx_t *tx, const kiss_params_t params[KISS_PORTS],
                    size_t n, uint32_t overruns_now, uint8_t out[LOOPBACK_RESULT_LEN])
{
    if (!lb->active) {
        return false;
    }
    if (lb->phase == PH_START) {
        if (lb->stopping) {
            goto finish; /* stopped between frames */
        }
        if (lb->sent >= lb->count) {
            goto finish;
        }
        if (modem_tx_test_start(tx, lb->port, loopback_frame, LOOPBACK_FRAME_LEN,
                                &params[lb->port])) {
            lb->got_ok = false;
            lb->got_cand = false;
            lb->phase = PH_TX;
        }
        return false;
    }
    if (lb->phase == PH_TX) {
        if (!modem_tx_test_busy(tx)) {
            /* Starts in the block after busy went false: ~1 ms longer than nominal, harmless. */
            lb->settle_left = (int32_t)lb->settle_samples;
            lb->phase = PH_SETTLE;
        }
        return false;
    }
    /* PH_SETTLE */
    lb->settle_left -= (int32_t)n;
    if (lb->settle_left > 0) {
        return false;
    }
    if (lb->got_ok) {
        lb->ok++;
    } else if (lb->got_cand) {
        lb->bad++;
    } else {
        lb->lost++;
    }
    lb->sent++;
    lb->phase = PH_START;
    if (lb->stopping || lb->sent >= lb->count) {
        goto finish;
    }
    return false;

finish:;
    uint32_t ov = overruns_now - lb->base_overruns;
    out[0] = lb->stopping && lb->sent < lb->count ? LOOPBACK_STOPPED : LOOPBACK_DONE;
    out[1] = lb->sent;
    out[2] = lb->ok;
    out[3] = lb->bad;
    out[4] = lb->lost;
    out[5] = ov > 255u ? 255u : (uint8_t)ov;
    lb->active = false;
    return true;
}
