/*
 * Settings log over two flash pages (HAL-free): every save appends a TNC_REC_SIZE record with a
 * higher sequence number; the newest record with a good CRC wins at load. A page is erased only
 * when the other one is full, so a power loss during a save leaves the previous record intact.
 * Flash access goes through settings_log_ops_t (HAL glue on the board, a RAM fake in tests).
 */
#ifndef SETTINGS_LOG_H
#define SETTINGS_LOG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tnc_settings.h"

#define SETTINGS_LOG_PAGE  2048u
#define SETTINGS_LOG_SLOTS (SETTINGS_LOG_PAGE / TNC_REC_SIZE) /* 32 */

typedef struct {
    /* false = the bytes are unreadable (ECC double error) */
    bool (*read)(void *ctx, unsigned page, uint32_t off, uint8_t *out, size_t n);
    bool (*erase)(void *ctx, unsigned page); /* page 0 or 1 */
    /* n and off multiples of 8 (flash double words) */
    bool (*program)(void *ctx, unsigned page, uint32_t off, const uint8_t *data, size_t n);
    void *ctx;
} settings_log_ops_t;

/* Newest valid record into out; false (out = defaults) if there is none. */
bool settings_log_load(const settings_log_ops_t *ops, tnc_settings_t *out);

/* Append s; false if erase, program or the read-back check failed (the previous record stays). */
bool settings_log_save(const settings_log_ops_t *ops, const tnc_settings_t *s);

#endif /* SETTINGS_LOG_H */
