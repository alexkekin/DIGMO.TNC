/*
 * Loopback test controller (no HAL): sends the stored test frame `count` times through the
 * transmit path without PTT, counts what the receiver reports for it. The modem task feeds it
 * every received frame (loopback_on_frame) and calls loopback_block once per block, after the
 * receiver and before modem_tx_process. Holding the transmit queue and switching the audio path
 * is the caller's business.
 *
 * Per frame, over the window from its start to the end of its settle time: a good-FCS copy equal to
 * the test frame -> ok; any other frame of the test speed -> bad candidate; at the end of the
 * window ok if there was an ok copy, else bad if there was a candidate, else lost.
 */
#ifndef LOOPBACK_H
#define LOOPBACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kiss.h"
#include "modem_rx.h"
#include "modem_tx.h"

#define LOOPBACK_FRAME_LEN KISS_MAX_DATA /* 338 */

/* AX.25 UI frame TEST <- DIGMO, info = bytes 0..255 then 66 x 0xFF; no FCS. */
extern const uint8_t loopback_frame[LOOPBACK_FRAME_LEN];

enum { LOOPBACK_INTERNAL = 0, LOOPBACK_PINS = 1 };
enum { LOOPBACK_DONE = 0, LOOPBACK_STOPPED = 1, LOOPBACK_BUSY = 2, LOOPBACK_BAD_ARGS = 3 };

#define LOOPBACK_RESULT_LEN 6u /* status, sent, ok, bad, lost, overruns */

typedef struct {
    /* private */
    uint32_t settle_samples;
    int32_t settle_left;
    uint32_t base_overruns;
    uint8_t phase;
    uint8_t port;
    uint8_t count, sent, ok, bad, lost;
    bool active, stopping;
    bool got_ok, got_cand;
} loopback_t;

void loopback_init(loopback_t *lb, float fs); /* settle = MODEM_TX_RX_MUTE_MS */

bool loopback_active(const loopback_t *lb);
uint8_t loopback_port(const loopback_t *lb);

/* Starts if not active (false when active, port >= KISS_PORTS or count 0); overruns_now = the
 * caller's late-block counter. */
bool loopback_start(loopback_t *lb, uint8_t port, uint8_t count, uint32_t overruns_now);

/* The frame in progress finishes and is counted, then the run ends with LOOPBACK_STOPPED. No-op
 * when not active. */
void loopback_stop(loopback_t *lb);

/* Every frame from modem_rx; true = consumed by the test (do not forward). While active all
 * frames are consumed; frames arriving before the first frame starts (PH_START) are not classified. */
bool loopback_on_frame(loopback_t *lb, modem_speed_t speed, const uint8_t *frame, size_t len,
                       bool fcs_ok);

/* Once per block after the receiver, before modem_tx_process: starts the next frame when the
 * previous one is over and settled. True when the run ended: out[LOOPBACK_RESULT_LEN] filled
 * (overruns = min(255, overruns_now - base)) and the test is no longer active. */
bool loopback_block(loopback_t *lb, modem_tx_t *tx, const kiss_params_t params[KISS_PORTS],
                    size_t n, uint32_t overruns_now, uint8_t out[LOOPBACK_RESULT_LEN]);

#endif /* LOOPBACK_H */
