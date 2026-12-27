/*
 * KISS p-persistent channel access (no HAL), one call per 1 ms block while a frame waits:
 * full duplex keys at once; otherwise wait while DCD is on, and on a clear channel draw a random
 * byte r: r <= P keys, else wait SlotTime (10 ms units) and draw again. DCD seen during the wait
 * cancels it, so the draw happens on the first clear block.
 */
#ifndef CSMA_H
#define CSMA_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t persist;   /* P: key when r <= persist, r uniform 0..255 */
    uint8_t slot_time; /* 10 ms units */
    bool full_duplex;
} csma_params_t;

typedef struct {
    uint32_t rng;       /* xorshift32 state */
    uint32_t slot_left; /* blocks until the next draw */
    uint32_t deferrals; /* failed draws (slots waited) */
} csma_t;

/* seed 0 is replaced by a fixed non-zero value. */
void csma_init(csma_t *c, uint32_t seed);

/* Start a new access attempt. */
void csma_reset(csma_t *c);

/* True = key now. */
bool csma_block(csma_t *c, const csma_params_t *p, bool dcd);

#endif /* CSMA_H */
