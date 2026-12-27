/* PC unit tests for app/diag (reset record and safe-mode decision). */
#include "diag.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

#define CSR_LPWR (1u << 31)
#define CSR_WWDG (1u << 30)
#define CSR_IWDG (1u << 29)
#define CSR_SFT  (1u << 28)
#define CSR_BOR  (1u << 27)
#define CSR_PIN  (1u << 26)
#define CSR_OBL  (1u << 25)

#define BID 0xB1D0C0DEu

static int rec_is_zero(const diag_rec_t *r)
{
    static const diag_rec_t z;
    return memcmp(r, &z, sizeof z) == 0;
}

/* Fresh valid store after a power-on boot. */
static void fresh(diag_store_t *s)
{
    memset(s, 0xA5, sizeof *s);
    CHECK(!diag_boot(s, DIAG_CAUSE_POWER, BID));
}

static void test_garbage_store_is_fresh(void)
{
    diag_store_t s;
    memset(&s, 0xA5, sizeof s);
    CHECK(!diag_boot(&s, DIAG_CAUSE_IWDG, BID));
    CHECK(s.fails == 0);
    CHECK(s.safe_mode == 0);
    CHECK(s.safe_resets == 0);
    CHECK(rec_is_zero(&s.cur) && rec_is_zero(&s.normal) && rec_is_zero(&s.safe));
    CHECK(s.magic == DIAG_MAGIC && s.magic_inv == ~DIAG_MAGIC);
}

static void test_power_on_clears_safe(void)
{
    diag_store_t s;
    fresh(&s);
    s.safe_mode = 1;
    s.fails = 3;
    CHECK(!diag_boot(&s, DIAG_CAUSE_POWER, BID));
    CHECK(s.safe_mode == 0);
    CHECK(s.fails == 0);
}

static void test_other_layout_is_fresh(void)
{
    diag_store_t s;
    fresh(&s);
    s.fails = 2;
    s.magic = 0x44470000u;
    CHECK(!diag_boot(&s, DIAG_CAUSE_PIN, BID));
    CHECK(s.fails == 0);
    CHECK(s.magic == DIAG_MAGIC);
}

/* Load probes: blocks processed, last and max cycles per block, last io tick; kept on failure. */
static void test_load_probe_kept_on_failure(void)
{
    diag_store_t s;
    fresh(&s);
    diag_note_load(&s, 1u, 90000u);
    diag_note_load(&s, 2u, 250000u);
    diag_note_load(&s, 3u, 200000u);
    diag_note_uptime(&s, 612u);
    CHECK(s.cur.blocks == 3u);
    CHECK(s.cur.cycles_last == 200000u);
    CHECK(s.cur.cycles_max == 250000u);
    CHECK(s.cur.uptime_ms == 612u);
    CHECK(!diag_boot(&s, DIAG_CAUSE_IWDG, BID));
    CHECK(s.normal.blocks == 3u && s.normal.cycles_max == 250000u);
    CHECK(s.normal.cycles_last == 200000u && s.normal.uptime_ms == 612u);
    CHECK(s.cur.blocks == 0u && s.cur.cycles_max == 0u && s.cur.uptime_ms == 0u);
}

static void test_hash_words(void)
{
    uint32_t a[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint32_t b[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(diag_hash_words(a, 8) == diag_hash_words(b, 8));
    b[5] ^= 1u;
    CHECK(diag_hash_words(a, 8) != diag_hash_words(b, 8));
    b[5] = a[5];
    b[0] ^= 0x80000000u;
    CHECK(diag_hash_words(a, 8) != diag_hash_words(b, 8));
    CHECK(diag_hash_words(a, 7) != diag_hash_words(a, 8));
}

static void test_other_build_is_fresh(void)
{
    diag_store_t s;
    fresh(&s);
    s.fails = 2;
    s.safe_resets = 4;
    s.cur.pc = 0x08001234u;
    CHECK(!diag_boot(&s, DIAG_CAUSE_PIN, BID + 1u)); /* reflash by DFU: a pin reset */
    CHECK(s.fails == 0 && s.safe_resets == 0);
    CHECK(rec_is_zero(&s.cur) && rec_is_zero(&s.normal) && rec_is_zero(&s.safe));
    CHECK(s.build_id == BID + 1u);
}

static void test_other_build_leaves_safe_mode(void)
{
    diag_store_t s;
    fresh(&s);
    s.safe_mode = 1;
    s.fails = 3;
    s.normal.fault = DIAG_FAULT_HARD;
    CHECK(!diag_boot(&s, DIAG_CAUSE_PIN, BID + 1u));
    CHECK(s.safe_mode == 0 && s.fails == 0 && s.normal.fault == DIAG_FAULT_NONE);
}

static void test_same_build_keeps_safe_mode(void)
{
    diag_store_t s;
    fresh(&s);
    s.safe_mode = 1;
    s.fails = 3;
    s.normal.fault = DIAG_FAULT_HARD;
    CHECK(diag_boot(&s, DIAG_CAUSE_PIN, BID));
    CHECK(s.safe_mode == 1 && s.fails == 3 && s.normal.fault == DIAG_FAULT_HARD);
}

static void test_cause_priority(void)
{
    CHECK(diag_cause_from_csr(CSR_IWDG | CSR_PIN) == DIAG_CAUSE_IWDG);
    CHECK(diag_cause_from_csr(CSR_BOR | CSR_PIN) == DIAG_CAUSE_POWER);
    CHECK(diag_cause_from_csr(CSR_PIN) == DIAG_CAUSE_PIN);
    CHECK(diag_cause_from_csr(CSR_SFT | CSR_PIN) == DIAG_CAUSE_SOFTWARE);
    CHECK(diag_cause_from_csr(0) == DIAG_CAUSE_NONE);
    CHECK(diag_cause_from_csr(CSR_WWDG | CSR_SFT) == DIAG_CAUSE_WWDG);
    CHECK(diag_cause_from_csr(CSR_IWDG | CSR_WWDG) == DIAG_CAUSE_IWDG);
    CHECK(diag_cause_from_csr(CSR_LPWR | CSR_OBL | CSR_PIN) == DIAG_CAUSE_LOWPOWER);
    CHECK(diag_cause_from_csr(CSR_OBL | CSR_PIN) == DIAG_CAUSE_OPTION);
}

/* One failed boot: reached stages, then watchdog reset. */
static bool failed_boot(diag_store_t *s)
{
    bool safe = diag_boot(s, DIAG_CAUSE_IWDG, BID);
    diag_stage(s, DIAG_STAGE_CLOCKS | DIAG_STAGE_USB);
    return safe;
}

static void test_two_failures_stay_normal(void)
{
    diag_store_t s;
    fresh(&s);
    diag_stage(&s, DIAG_STAGE_CLOCKS | DIAG_STAGE_USB);
    CHECK(!failed_boot(&s));
    CHECK(s.fails == 1);
    CHECK(!failed_boot(&s));
    CHECK(s.fails == 2);
    CHECK(s.safe_mode == 0);
}

static void test_third_failure_enters_safe(void)
{
    diag_store_t s;
    fresh(&s);
    diag_stage(&s, DIAG_STAGE_CLOCKS | DIAG_STAGE_USB);
    CHECK(!failed_boot(&s));
    CHECK(!failed_boot(&s));
    CHECK(failed_boot(&s));
    CHECK(s.safe_mode == 1);
    CHECK(s.normal.stages == (DIAG_STAGE_CLOCKS | DIAG_STAGE_USB));
    CHECK(s.normal.fault == DIAG_FAULT_WATCHDOG);
    CHECK(s.normal.cause == DIAG_CAUSE_IWDG);
}

static void test_safe_reset_keeps_normal_record(void)
{
    diag_store_t s;
    fresh(&s);
    diag_stage(&s, DIAG_STAGE_CLOCKS);
    failed_boot(&s);
    failed_boot(&s);
    CHECK(failed_boot(&s));
    diag_rec_t normal = s.normal;

    diag_fault(&s, DIAG_FAULT_HARD, 0x08001234u, 0, 0, 0, 0);
    CHECK(diag_boot(&s, DIAG_CAUSE_SOFTWARE, BID));
    CHECK(s.safe.pc == 0x08001234u);
    CHECK(s.safe.fault == DIAG_FAULT_HARD);
    CHECK(s.safe_resets == 1);
    CHECK(memcmp(&s.normal, &normal, sizeof normal) == 0);
    CHECK(s.safe_mode == 1);
}

/* Error_Handler and the fault handlers reset with NVIC_SystemReset: cause SOFTWARE, the fault
 * kept, the boot counted as failed; three in a row give safe mode. */
static void test_fault_software_reset_counts(void)
{
    diag_store_t s;
    fresh(&s);
    for (unsigned i = 0; i < DIAG_FAILS_TO_SAFE; i++) {
        diag_stage(&s, DIAG_STAGE_CLOCKS);
        diag_fault(&s, DIAG_FAULT_ERROR_HANDLER, 0x08000101u, 0, 0, 0, 0);
        bool safe = diag_boot(&s, DIAG_CAUSE_SOFTWARE, BID);
        CHECK(safe == (i + 1u == DIAG_FAILS_TO_SAFE));
        CHECK(s.fails == i + 1u);
        CHECK(s.normal.cause == DIAG_CAUSE_SOFTWARE);
        CHECK(s.normal.fault == DIAG_FAULT_ERROR_HANDLER);
        CHECK(s.normal.pc == 0x08000101u);
        CHECK(s.normal.stages == DIAG_STAGE_CLOCKS);
    }
}

static void test_stable_clears_fails(void)
{
    diag_store_t s;
    fresh(&s);
    diag_stage(&s, DIAG_STAGE_CLOCKS);
    failed_boot(&s);
    failed_boot(&s);
    CHECK(s.fails == 2);
    diag_stable(&s);
    CHECK(s.fails == 0);
    CHECK(!diag_boot(&s, DIAG_CAUSE_PIN, BID));
    CHECK(s.fails == 0);
}

static void test_crash_after_stable(void)
{
    diag_store_t s;
    fresh(&s);
    diag_stage(&s, DIAG_STAGE_CLOCKS);
    diag_stable(&s);
    diag_fault(&s, DIAG_FAULT_ERROR_HANDLER, 0x08000100u, 0, 0, 0, 0);
    CHECK(!diag_boot(&s, DIAG_CAUSE_IWDG, BID));
    CHECK(s.fails == 0);
    CHECK(s.normal.pc == 0x08000100u);
    CHECK(s.normal.fault == DIAG_FAULT_ERROR_HANDLER);
    CHECK(rec_is_zero(&s.cur));
}

static void test_first_fault_wins(void)
{
    diag_store_t s;
    fresh(&s);
    diag_fault(&s, DIAG_FAULT_STACK, 0x08000001u, 0x08000002u, 0x10, 0, 0x20000000u);
    diag_fault(&s, DIAG_FAULT_ERROR_HANDLER, 0x08000999u, 0, 0, 0, 0);
    CHECK(s.cur.fault == DIAG_FAULT_STACK);
    CHECK(s.cur.pc == 0x08000001u);
    CHECK(s.cur.lr == 0x08000002u);
    CHECK(s.cur.cfsr == 0x10u);
    CHECK(s.cur.addr == 0x20000000u);
}

static void test_hfsr_bits_and_wd(void)
{
    diag_store_t s;
    fresh(&s);
    diag_fault(&s, DIAG_FAULT_HARD, 0, 0, 0, (1u << 1) | (1u << 30) | (1u << 31), 0);
    CHECK(s.cur.hfsr_bits == 7);
    diag_note_wd(&s, 0x2);
    CHECK(s.cur.wd_mask == 0x2);
}

static void test_info_word(void)
{
    diag_rec_t r;
    memset(&r, 0, sizeof r);
    r.cause = DIAG_CAUSE_IWDG;
    r.fault = DIAG_FAULT_HARD;
    r.wd_mask = 0x2;
    r.hfsr_bits = 0x2; /* FORCED */
    CHECK(diag_info_word(&r) == (4u | (2u << 8) | (2u << 16) | (1u << 25)));
}

int main(void)
{
    test_garbage_store_is_fresh();
    test_power_on_clears_safe();
    test_other_layout_is_fresh();
    test_hash_words();
    test_load_probe_kept_on_failure();
    test_other_build_is_fresh();
    test_other_build_leaves_safe_mode();
    test_same_build_keeps_safe_mode();
    test_cause_priority();
    test_two_failures_stay_normal();
    test_third_failure_enters_safe();
    test_safe_reset_keeps_normal_record();
    test_fault_software_reset_counts();
    test_stable_clears_fails();
    test_crash_after_stable();
    test_first_fault_wins();
    test_hfsr_bits_and_wd();
    test_info_word();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all diag tests passed\n");
    return EXIT_SUCCESS;
}
