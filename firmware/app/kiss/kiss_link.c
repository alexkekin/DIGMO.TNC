#include "kiss_link.h"

#include <string.h>

void kiss_link_init(kiss_link_t *l)
{
    memset(l, 0, sizeof *l);
}

void kiss_link_poll(kiss_link_t *l, uint32_t now_ms)
{
    if (l->in_flight && !l->stalled && (uint32_t)(now_ms - l->start_ms) >= KISS_LINK_STALL_MS) {
        l->stalled = true;
        l->stats.stalls++;
        l->stats.drop_stalled++; /* the stuck frame */
    }
}

kiss_link_action_t kiss_link_offer(kiss_link_t *l, bool configured, bool tx_busy, uint32_t now_ms)
{
    if (configured && tx_busy && !l->in_flight) {
        /* The endpoint carries a transfer we do not track: one started on a new configuration
         * after a re-init cleared our flag. Its buffer must not be overwritten; track it from now
         * so the stall timer still applies. */
        l->in_flight = true;
        l->start_ms = now_ms;
    }
    kiss_link_poll(l, now_ms);
    if (!configured) {
        l->stats.drop_unconfigured++;
        return KISS_LINK_DROP;
    }
    if (l->stalled) {
        l->stats.drop_stalled++;
        return KISS_LINK_DROP;
    }
    if (l->in_flight) {
        return KISS_LINK_WAIT;
    }
    return KISS_LINK_SEND;
}

void kiss_link_tx_result(kiss_link_t *l, bool ok, uint32_t now_ms)
{
    if (ok) {
        l->in_flight = true;
        l->start_ms = now_ms;
        l->stats.sent++;
    } else {
        l->stats.drop_busy++;
    }
}

void kiss_link_tx_complete(kiss_link_t *l)
{
    l->in_flight = false;
    l->stalled = false;
}

void kiss_link_reinit(kiss_link_t *l)
{
    kiss_link_tx_complete(l);
}
