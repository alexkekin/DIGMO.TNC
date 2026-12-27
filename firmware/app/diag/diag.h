/* Reset record and safe-mode decision. No HAL: the record lives in a no-init RAM section
 * owned by the board layer; this module only manipulates the structure. */
#ifndef DIAG_H
#define DIAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "diag_ids.h"

typedef struct {
    uint8_t cause, fault, wd_mask, hfsr_bits;
    uint16_t stages, reserved;
    uint32_t pc, lr, cfsr, addr;
    /* Load probe (instrumentation): modem blocks processed this boot, DWT cycles of the last
     * and the slowest block, and the uptime at the last io tick (shows when io stopped). */
    uint32_t blocks, cycles_max, cycles_last, uptime_ms;
} diag_rec_t; /* 40 B */

typedef struct {
    uint32_t magic;
    diag_rec_t cur, normal, safe;
    uint8_t fails, safe_mode;
    uint16_t safe_resets;
    uint32_t build_id; /* image that wrote the record: a reflash starts a fresh store */
    uint32_t magic_inv; /* ~magic */
} diag_store_t;

#define DIAG_MAGIC 0x44470003u /* "DG" + layout version 3 (load probe added) */
#define DIAG_FAILS_TO_SAFE 3u
#define DIAG_STABLE_MS 5000u

/* Reset cause from the RCC_CSR flags (STM32G4 layout). */
diag_cause_t diag_cause_from_csr(uint32_t csr);

/* Called once at start with the cause of this reset and the identifier of this firmware image.
 * A record written by another image (reflash without a power cycle) is discarded like a bad one.
 * Returns true = safe mode this boot. */
bool diag_boot(diag_store_t *s, diag_cause_t cause, uint32_t build_id);

/* 32-bit FNV-1a over 32-bit words (HAL-free; diag_board.c hashes the flashed image with it). */
uint32_t diag_hash_words(const uint32_t *p, size_t n);

void diag_stage(diag_store_t *s, uint16_t stage_bits);
void diag_stable(diag_store_t *s);
void diag_fault(diag_store_t *s, diag_fault_t f, uint32_t pc, uint32_t lr, uint32_t cfsr,
                uint32_t hfsr, uint32_t addr);
void diag_note_wd(diag_store_t *s, uint8_t mask);
/* Load probe: called by the modem task once per processed block, and by the io task each tick. */
void diag_note_load(diag_store_t *s, uint32_t blocks, uint32_t cycles);
void diag_note_uptime(diag_store_t *s, uint32_t ms);
uint32_t diag_info_word(const diag_rec_t *r);

#endif
