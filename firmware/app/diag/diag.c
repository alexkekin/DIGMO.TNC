#include "diag.h"

#include <string.h>

/* STM32G4 RCC_CSR reset flags (local constants, no HAL). */
#define CSR_LPWRRSTF (1u << 31)
#define CSR_WWDGRSTF (1u << 30)
#define CSR_IWDGRSTF (1u << 29)
#define CSR_SFTRSTF  (1u << 28)
#define CSR_BORRSTF  (1u << 27)
#define CSR_PINRSTF  (1u << 26)
#define CSR_OBLRSTF  (1u << 25)

#define HFSR_VECTTBL (1u << 1)
#define HFSR_FORCED  (1u << 30)
#define HFSR_DEBUGEVT (1u << 31)

diag_cause_t diag_cause_from_csr(uint32_t csr)
{
    if (csr & CSR_BORRSTF)  return DIAG_CAUSE_POWER;
    if (csr & CSR_IWDGRSTF) return DIAG_CAUSE_IWDG;
    if (csr & CSR_WWDGRSTF) return DIAG_CAUSE_WWDG;
    if (csr & CSR_SFTRSTF)  return DIAG_CAUSE_SOFTWARE;
    if (csr & CSR_LPWRRSTF) return DIAG_CAUSE_LOWPOWER;
    if (csr & CSR_OBLRSTF)  return DIAG_CAUSE_OPTION;
    if (csr & CSR_PINRSTF)  return DIAG_CAUSE_PIN;
    return DIAG_CAUSE_NONE;
}

uint32_t diag_hash_words(const uint32_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++) {
        h = (h ^ p[i]) * 16777619u;
    }
    return h;
}

bool diag_boot(diag_store_t *s, diag_cause_t cause, uint32_t build_id)
{
    if (s->magic != DIAG_MAGIC || s->magic_inv != ~DIAG_MAGIC || s->build_id != build_id ||
        cause == DIAG_CAUSE_POWER) {
        memset(s, 0, sizeof *s);
        s->magic = DIAG_MAGIC;
        s->build_id = build_id;
        s->magic_inv = ~DIAG_MAGIC;
        return false;
    }

    diag_rec_t prev = s->cur;
    prev.cause = (uint8_t)cause;
    if (prev.fault == DIAG_FAULT_NONE && cause == DIAG_CAUSE_IWDG) {
        prev.fault = DIAG_FAULT_WATCHDOG;
    }

    if (s->safe_mode) {
        s->safe = prev;
        if (s->safe_resets < UINT16_MAX) {
            s->safe_resets++;
        }
    } else if (!(prev.stages & DIAG_STAGE_STABLE)) {
        if (s->fails < UINT8_MAX) {
            s->fails++;
        }
        s->normal = prev;
        if (s->fails >= DIAG_FAILS_TO_SAFE) {
            s->safe_mode = 1;
        }
    } else if (prev.fault != DIAG_FAULT_NONE) {
        s->normal = prev;
    }

    memset(&s->cur, 0, sizeof s->cur);
    return s->safe_mode != 0;
}

void diag_stage(diag_store_t *s, uint16_t stage_bits)
{
    s->cur.stages |= stage_bits;
}

void diag_stable(diag_store_t *s)
{
    s->cur.stages |= DIAG_STAGE_STABLE;
    if (!s->safe_mode) {
        s->fails = 0;
    }
}

void diag_fault(diag_store_t *s, diag_fault_t f, uint32_t pc, uint32_t lr, uint32_t cfsr,
                uint32_t hfsr, uint32_t addr)
{
    if (s->cur.fault != DIAG_FAULT_NONE) {
        return;
    }
    s->cur.fault = (uint8_t)f;
    s->cur.pc = pc;
    s->cur.lr = lr;
    s->cur.cfsr = cfsr;
    s->cur.addr = addr;
    s->cur.hfsr_bits = (uint8_t)(((hfsr & HFSR_VECTTBL) ? 1u : 0u) |
                                 ((hfsr & HFSR_FORCED) ? 2u : 0u) |
                                 ((hfsr & HFSR_DEBUGEVT) ? 4u : 0u));
}

void diag_note_wd(diag_store_t *s, uint8_t mask)
{
    s->cur.wd_mask = mask;
}

void diag_note_load(diag_store_t *s, uint32_t blocks, uint32_t cycles)
{
    s->cur.blocks = blocks;
    s->cur.cycles_last = cycles;
    if (cycles > s->cur.cycles_max) {
        s->cur.cycles_max = cycles;
    }
}

void diag_note_uptime(diag_store_t *s, uint32_t ms)
{
    s->cur.uptime_ms = ms;
}

uint32_t diag_info_word(const diag_rec_t *r)
{
    return ((uint32_t)r->cause << DIAG_INFO_CAUSE_SHIFT) |
           ((uint32_t)r->fault << DIAG_INFO_FAULT_SHIFT) |
           ((uint32_t)r->wd_mask << DIAG_INFO_WD_SHIFT) |
           ((uint32_t)(r->hfsr_bits & 7u) << DIAG_INFO_HFSR_SHIFT);
}
