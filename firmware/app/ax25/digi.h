/*
 * APRS fill-in digipeater core (HAL-free).
 * Repeats only UI frames (control 0x03, PID 0xF0). Acts on the first digipeater
 * address whose H bit is clear: MYCALL -> H set; WIDE1-1 -> replaced by MYCALL
 * with H set (length unchanged). Anything else, and frames from MYCALL itself
 * (call and SSID), are ignored. Duplicates (CRC-16 of the frame without the
 * digipeater path) seen within DIGI_DUPE_MS are suppressed.
 */
#ifndef DIGI_H
#define DIGI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ax25_call.h"

#define DIGI_DUPE_MS    30000u
#define DIGI_DUPE_SLOTS 32u

typedef struct {
    uint32_t repeated;  /* frames output for transmission */
    uint32_t dupes;     /* would be repeated, but seen within DIGI_DUPE_MS */
    uint32_t ignored;   /* every other frame */
} digi_stats_t;

typedef struct {
    uint8_t mycall[7];                 /* AX.25 form, H bit clear */
    ax25_call_t call;
    struct { uint32_t t; uint16_t fp; bool used; } dupe[DIGI_DUPE_SLOTS];
    digi_stats_t stats;
} digi_t;

/* mycall must be set (ax25_call_is_set): an all-zero call would match all-zero addresses. */
void digi_init(digi_t *d, const ax25_call_t *mycall);

/* frame without FCS. True: *out (capacity max, if non-NULL) holds the frame to transmit,
 * *out_len its length. out must not overlap frame. False: nothing to transmit, *out and
 * *out_len untouched. */
bool digi_process(digi_t *d, const uint8_t *frame, size_t len, uint32_t now_ms,
                  uint8_t *out, size_t max, size_t *out_len);

#endif /* DIGI_H */
