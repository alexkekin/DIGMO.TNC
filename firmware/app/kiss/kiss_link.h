/*
 * Host link decisions (no HAL, no RTOS): whether a received frame waiting for the host is sent
 * over USB now, kept for later, or dropped.
 *
 * - USB not configured: drop at once (a board left unplugged must not deliver stale frames).
 * - A transfer not completed in KISS_LINK_STALL_MS: the link is "stalled" (enumerated, but no
 *   program has the port open). The stuck frame counts as dropped and every frame offered while
 *   stalled is dropped at once; the next TX complete or a CDC re-init clears the stall.
 *
 * Times are ms ticks in uint32_t arithmetic (wrap-safe). All calls from one task (io).
 */
#ifndef KISS_LINK_H
#define KISS_LINK_H

#include <stdbool.h>
#include <stdint.h>

#define KISS_LINK_STALL_MS 100u

typedef enum { KISS_LINK_WAIT, KISS_LINK_SEND, KISS_LINK_DROP } kiss_link_action_t;

typedef struct {
    uint32_t sent;              /* transfers started */
    uint32_t drop_unconfigured; /* frames dropped: USB not configured */
    uint32_t drop_stalled;      /* frames dropped while stalled, plus each stuck frame */
    uint32_t drop_busy;         /* CDC_Transmit_FS refused a frame we expected to send */
    uint32_t stalls;            /* times the link entered the stalled state */
} kiss_link_stats_t;

typedef struct {
    bool in_flight;
    bool stalled;
    uint32_t start_ms;
    kiss_link_stats_t stats;
} kiss_link_t;

void kiss_link_init(kiss_link_t *l);

/* A transfer in flight for KISS_LINK_STALL_MS or longer -> stalled. */
void kiss_link_poll(kiss_link_t *l, uint32_t now_ms);

/* A frame is waiting; tx_busy = the IN endpoint is busy right now. Configured, busy and not in
 * flight -> in flight from now_ms (a transfer started after a re-init). Then poll. Not configured
 * -> DROP; stalled -> DROP; in flight -> WAIT; else SEND (the caller starts the transfer and
 * reports it with kiss_link_tx_result). DROP counts the frame. */
kiss_link_action_t kiss_link_offer(kiss_link_t *l, bool configured, bool tx_busy, uint32_t now_ms);

/* After SEND: ok -> transfer in flight since now_ms; !ok -> frame counted in drop_busy. */
void kiss_link_tx_result(kiss_link_t *l, bool ok, uint32_t now_ms);

/* TX complete: clears in flight and stall. */
void kiss_link_tx_complete(kiss_link_t *l);

/* CDC (re)init: same as TX complete, no counters touched. */
void kiss_link_reinit(kiss_link_t *l);

#endif /* KISS_LINK_H */
