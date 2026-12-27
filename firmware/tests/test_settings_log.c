/* PC unit tests for app/kiss/settings_log over a RAM fake of two flash pages. */
#include "settings_log.h"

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

typedef struct {
    uint8_t mem[2][SETTINGS_LOG_PAGE];
    unsigned erases;
    int ecc_page;      /* read() of this page/slot fails (ECC double error) */
    uint32_t ecc_off;
    bool fail_program;
    size_t short_program; /* > 0: program only this many bytes of the next write */
} fake_t;

static bool f_read(void *ctx, unsigned page, uint32_t off, uint8_t *out, size_t n)
{
    fake_t *f = ctx;
    if (page > 1u || off + n > SETTINGS_LOG_PAGE) {
        return false;
    }
    memcpy(out, &f->mem[page][off], n);
    return !((int)page == f->ecc_page && off == f->ecc_off);
}

static bool f_erase(void *ctx, unsigned page)
{
    fake_t *f = ctx;
    if (page > 1u) {
        return false;
    }
    memset(f->mem[page], 0xFF, SETTINGS_LOG_PAGE);
    f->erases++;
    return true;
}

static bool f_program(void *ctx, unsigned page, uint32_t off, const uint8_t *data, size_t n)
{
    fake_t *f = ctx;
    if (page > 1u || off + n > SETTINGS_LOG_PAGE || n % 8u != 0u || off % 8u != 0u) {
        return false;
    }
    if (f->fail_program) {
        return false;
    }
    if (f->short_program > 0u) {
        n = f->short_program;
        f->short_program = 0;
    }
    for (size_t i = 0; i < n; i++) {
        if (f->mem[page][off + i] != 0xFFu) {
            return false; /* flash: program only erased double words */
        }
        f->mem[page][off + i] = data[i];
    }
    return true;
}

static fake_t g_f;
static settings_log_ops_t g_ops;

static void fresh(void)
{
    memset(&g_f, 0xFF, sizeof g_f.mem);
    g_f.erases = 0;
    g_f.ecc_page = -1;
    g_f.ecc_off = 0;
    g_f.fail_program = false;
    g_f.short_program = 0;
    g_ops = (settings_log_ops_t){ f_read, f_erase, f_program, &g_f };
}

static void value(tnc_settings_t *s, unsigned v)
{
    tnc_settings_defaults(s);
    s->kiss[0].txdelay = (uint8_t)v;
    s->kiss[0].persist = (uint8_t)(v >> 8);
    s->hw.output_gain = (uint8_t)(v * 7u);
    s->hw.modem_type = (v & 1u) ? TNC_MODEM_300 : TNC_MODEM_1200;
}

static bool same(const tnc_settings_t *a, const tnc_settings_t *b)
{
    tnc_settings_t x = *a, y = *b;
    uint8_t ra[TNC_REC_SIZE], rb[TNC_REC_SIZE];
    tnc_rec_encode(&x, 1u, ra);
    tnc_rec_encode(&y, 1u, rb);
    return memcmp(ra, rb, sizeof ra) == 0;
}

static void test_empty_loads_defaults(void)
{
    fresh();
    tnc_settings_t s, d;
    value(&s, 99u);
    tnc_settings_defaults(&d);
    CHECK(!settings_log_load(&g_ops, &s));
    CHECK(same(&s, &d));
}

static void test_save_load(void)
{
    fresh();
    tnc_settings_t a, b, out;
    value(&a, 1u);
    value(&b, 2u);
    CHECK(settings_log_save(&g_ops, &a));
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &a));
    CHECK(settings_log_save(&g_ops, &b));
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &b));
    CHECK(g_f.erases == 0u);
}

static void test_many_saves_wrap(void)
{
    fresh();
    tnc_settings_t a, out;
    for (unsigned i = 1; i <= 200u; i++) {
        value(&a, i);
        CHECK(settings_log_save(&g_ops, &a));
        CHECK(settings_log_load(&g_ops, &out));
        CHECK(same(&out, &a)); /* the newest survives every erase */
    }
    CHECK(g_f.erases == 6u); /* 200 records, 32 per page: pages switch 6 times */
}

static void test_torn_record_skipped(void)
{
    fresh();
    tnc_settings_t a, b, out;
    value(&a, 1u);
    value(&b, 2u);
    CHECK(settings_log_save(&g_ops, &a));
    g_f.short_program = 16u; /* power lost half way */
    CHECK(!settings_log_save(&g_ops, &b));
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &a));
    CHECK(settings_log_save(&g_ops, &b));
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &b));
}

static void test_ecc_slot_skipped(void)
{
    fresh();
    tnc_settings_t a, b, out;
    value(&a, 1u);
    value(&b, 2u);
    CHECK(settings_log_save(&g_ops, &a));
    CHECK(settings_log_save(&g_ops, &b));
    g_f.ecc_page = 0;
    g_f.ecc_off = TNC_REC_SIZE; /* b's slot */
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &a));
}

static void test_garbage_pages(void)
{
    fresh();
    for (unsigned p = 0; p < 2u; p++) {
        for (unsigned i = 0; i < SETTINGS_LOG_PAGE; i++) {
            g_f.mem[p][i] = (uint8_t)(i * 31u + p);
        }
    }
    tnc_settings_t a, out;
    CHECK(!settings_log_load(&g_ops, &out));
    value(&a, 5u);
    CHECK(settings_log_save(&g_ops, &a));
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &a));
}

static void test_program_failure(void)
{
    fresh();
    tnc_settings_t a, b, out;
    value(&a, 1u);
    value(&b, 2u);
    CHECK(settings_log_save(&g_ops, &a));
    g_f.fail_program = true;
    CHECK(!settings_log_save(&g_ops, &b));
    g_f.fail_program = false;
    CHECK(settings_log_load(&g_ops, &out));
    CHECK(same(&out, &a));
}

int main(void)
{
    test_empty_loads_defaults();
    test_save_load();
    test_many_saves_wrap();
    test_torn_record_skipped();
    test_ecc_slot_skipped();
    test_garbage_pages();
    test_program_failure();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all settings_log tests passed\n");
    return EXIT_SUCCESS;
}
