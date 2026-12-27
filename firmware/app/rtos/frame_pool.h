/*
 * Fixed pool of frame slots (no HAL, no RTOS) over caller-provided storage: one task takes a
 * slot, fills it with a frame and posts its index to another task, which returns the slot when
 * done. Used for received frames (modem -> io) and frames to transmit (io -> modem).
 *
 * Lock-free (C11 atomics on a free bitmap): get and put may run in different tasks at once.
 */
#ifndef FRAME_POOL_H
#define FRAME_POOL_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "kiss.h"

#define FRAME_POOL_MAX_SLOTS 8u

typedef struct {
    uint16_t len;
    uint8_t port; /* KISS port (always 0) */
    bool fcs_ok;  /* received frames only: FCS good (false = PASSALL frame); unused for TX */
    uint8_t data[KISS_MAX_DATA];
} frame_slot_t;

typedef struct {
    atomic_uint free_mask; /* bit i set = slot i free */
    frame_slot_t *slots;
    unsigned n;
} frame_pool_t;

/* All n slots free; 1 <= n <= FRAME_POOL_MAX_SLOTS (larger n is clamped). */
void frame_pool_init(frame_pool_t *p, frame_slot_t *slots, unsigned n);

/* Index of a slot now owned by the caller, or -1 if none is free. */
int frame_pool_get(frame_pool_t *p);

/* Return slot idx; false (and nothing changes) if idx >= n or the slot is already free. */
bool frame_pool_put(frame_pool_t *p, unsigned idx);

frame_slot_t *frame_pool_slot(frame_pool_t *p, unsigned idx);

#endif /* FRAME_POOL_H */
