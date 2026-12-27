/*
 * Simulated bootloader behind transport_t: wraps boot_server_handle with RAM flash ops, with a
 * virtual clock (read() with nothing queued advances `now` by the timeout and returns 0).
 */
#ifndef DIGMO_FAKE_BOOT_H
#define DIGMO_FAKE_BOOT_H

#include <stdbool.h>
#include <stdint.h>

#include "app_image.h"
#include "transport.h"

#define FAKE_BOOT_ORDER_MAX 128

typedef struct {
    int writes, erases, runs;
    uint32_t order[FAKE_BOOT_ORDER_MAX]; /* offsets of the WRITEs in arrival order */
} fake_boot_stats_t;

/* region: APP_REGION_SIZE bytes, filled with 0xFF. Resets all knobs and counters. */
transport_t *fake_boot_open(uint8_t *region);
const fake_boot_stats_t *fake_boot_stats(void);

void fake_boot_drop_after_writes(int n);   /* WRITE number n+1 and everything later: no reply */
void fake_boot_fail_program(bool on);      /* flash program fails */
void fake_boot_corrupt_at(int32_t offset); /* flip that byte after the WRITE covering it; -1 = off */

#endif
