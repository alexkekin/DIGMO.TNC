/* PC unit tests for app/kiss/tnc_stats. */
#include "tnc_stats.h"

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

static modem_task_stats_t g_m;
static kiss_stats_t g_k;
static tnc_stat_t g_out[128];

static uint32_t value_of(size_t n, uint8_t id)
{
    for (size_t i = 0; i < n; i++) {
        if (g_out[i].id == id) {
            return g_out[i].value;
        }
    }
    CHECK(!"id not found");
    return 0;
}

static void test_ids_unique_and_count(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, NULL, 0, 0, g_out, 128);
    CHECK(n == TNC_STAT_COUNT - 1u);
    for (size_t i = 0; i < n; i++) {
        CHECK(g_out[i].id == i + 1u);
    }
    CHECK(TNC_STAT_COUNT - 1u >= 45u); /* every counter of both structs plus uptime and gain */
    CHECK(TNC_STAT_COUNT - 1u <= 120u); /* fits inside 3 KISS stats frames (40 * 3) */
}

static void test_values(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    g_m.clipped = 7u;
    g_m.load.overruns = 3u;
    g_m.tx.frames_sent = 11u;
    g_m.rx_good[1] = 4u;
    g_m.rx_good[2] = 6u;
    g_m.rx_bad[2] = 2u;
    g_m.rx_good[3] = 8u;
    g_m.rx_bad[3] = 1u;
    g_m.rx_fx25_ok = 21u;
    g_m.rx_fx25_err_bytes = 33u;
    g_m.rx_fx25_bad = 4u;
    g_m.tx.fx25_sent = 17u;
    g_m.tx.fx25_fallback = 2u;
    g_m.stack_idle = 99u;
    g_k.link.sent = 9u;
    g_k.host.bad_escape = 2u;
    g_k.save_errors = 1u;
    g_m.adjust_silent = 5u;
    g_k.digi_repeated = 12u;
    g_k.digi_dupes = 13u;
    g_k.digi_drop_full = 14u;
    g_k.host_bytes_ignored = 15u;
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, NULL, 100u, 3u, g_out, 128);
    CHECK(value_of(n, TNC_STAT_UPTIME_S) == 100u);
    CHECK(value_of(n, TNC_STAT_INPUT_GAIN) == 3u);
    CHECK(value_of(n, TNC_STAT_CLIPPED) == 7u);
    CHECK(value_of(n, TNC_STAT_LOAD_OVERRUNS) == 3u);
    CHECK(value_of(n, TNC_STAT_TX_FRAMES_SENT) == 11u);
    CHECK(value_of(n, TNC_STAT_RX_GOOD_300) == 4u);
    CHECK(value_of(n, TNC_STAT_RX_GOOD_9600) == 6u);
    CHECK(value_of(n, TNC_STAT_RX_BAD_9600) == 2u);
    CHECK(value_of(n, TNC_STAT_RX_GOOD_M17) == 8u);
    CHECK(value_of(n, TNC_STAT_RX_BAD_M17) == 1u);
    CHECK(value_of(n, TNC_STAT_RX_FX25_OK) == 21u);
    CHECK(value_of(n, TNC_STAT_RX_FX25_ERR_BYTES) == 33u);
    CHECK(value_of(n, TNC_STAT_RX_FX25_BAD) == 4u);
    CHECK(value_of(n, TNC_STAT_TX_FX25_SENT) == 17u);
    CHECK(value_of(n, TNC_STAT_TX_FX25_FALLBACK) == 2u);
    CHECK(value_of(n, TNC_STAT_STACK_IDLE) == 99u);
    CHECK(value_of(n, TNC_STAT_LINK_SENT) == 9u);
    CHECK(value_of(n, TNC_STAT_HOST_BAD_ESCAPE) == 2u);
    CHECK(value_of(n, TNC_STAT_SAVE_ERRORS) == 1u);
    CHECK(value_of(n, TNC_STAT_ADJUST_SILENT) == 5u);
    CHECK(value_of(n, TNC_STAT_DIGI_REPEATED) == 12u);
    CHECK(value_of(n, TNC_STAT_DIGI_DUPES) == 13u);
    CHECK(value_of(n, TNC_STAT_DIGI_DROP_FULL) == 14u);
    CHECK(value_of(n, TNC_STAT_HOST_BYTES_IGNORED) == 15u);
}

/* Stage profile: gauges from the modem task (not baselined by a reset). */
static void test_stage_gauges(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    g_m.stage_bpf = 40000u;
    g_m.stage_1200 = 90000u;
    g_m.stage_300 = 50000u;
    g_m.stage_9600 = 12000u;
    g_m.stage_m17 = 34000u;
    tnc_stats_reset(&t, &g_m, &g_k);
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, NULL, 0, 0, g_out, 128);
    CHECK(value_of(n, TNC_STAT_STAGE_BPF) == 40000u);
    CHECK(value_of(n, TNC_STAT_STAGE_1200) == 90000u);
    CHECK(value_of(n, TNC_STAT_STAGE_300) == 50000u);
    CHECK(value_of(n, TNC_STAT_STAGE_9600) == 12000u);
    CHECK(value_of(n, TNC_STAT_STAGE_M17) == 34000u);
}

static void test_reset_baseline(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    g_m.adjust_silent = 2u;
    g_m.clipped = 7u;
    g_m.peak = 1000u;
    g_k.link.sent = 5u;
    g_k.digi_repeated = 4u;
    g_k.host_bytes_ignored = 100u;
    tnc_stats_reset(&t, &g_m, &g_k);
    g_m.adjust_silent = 3u;
    g_m.clipped = 10u;
    g_k.link.sent = 6u;
    g_k.digi_repeated = 6u;
    g_k.host_bytes_ignored = 130u;
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, NULL, 50u, 1u, g_out, 128);
    CHECK(value_of(n, TNC_STAT_CLIPPED) == 3u);
    CHECK(value_of(n, TNC_STAT_LINK_SENT) == 1u);
    CHECK(value_of(n, TNC_STAT_ADJUST_SILENT) == 1u);
    CHECK(value_of(n, TNC_STAT_DIGI_REPEATED) == 2u);
    CHECK(value_of(n, TNC_STAT_HOST_BYTES_IGNORED) == 30u);
    CHECK(value_of(n, TNC_STAT_PEAK) == 1000u);  /* gauge */
    CHECK(value_of(n, TNC_STAT_UPTIME_S) == 50u); /* gauge */
}

static void test_max_respected(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, NULL, 0, 0, g_out, 5);
    CHECK(n == 5u);
    for (size_t i = 0; i < n; i++) {
        CHECK(g_out[i].id == i + 1u);
    }
}

static diag_store_t make_store(void)
{
    diag_store_t d;
    memset(&d, 0, sizeof d);
    d.safe_mode = 1;
    d.fails = 3;
    d.safe_resets = 2;
    d.normal.cause = DIAG_CAUSE_IWDG;
    d.normal.fault = DIAG_FAULT_HARD;
    d.normal.pc = 0x08001234u;
    d.normal.lr = 0x08005678u;
    d.normal.cfsr = 0x82u;
    d.normal.addr = 0x20000010u;
    d.normal.stages = 0x1Fu;
    d.normal.blocks = 812u;
    d.normal.cycles_max = 250000u;
    d.normal.cycles_last = 200000u;
    d.normal.uptime_ms = 612u;
    d.safe.cause = DIAG_CAUSE_SOFTWARE;
    d.safe.pc = 0x0800AAAAu;
    return d;
}

static void test_stat_count(void)
{
    CHECK(TNC_STAT_COUNT == 99);
    CHECK(TNC_STAT_STAGE_BPF == 78);
    CHECK(TNC_STAT_STAGE_300 == 80);
    CHECK(TNC_STAT_RX_GOOD_9600 == 81);
    CHECK(TNC_STAT_RX_BAD_9600 == 82);
    CHECK(TNC_STAT_STAGE_9600 == 83);
    CHECK(TNC_STAT_RX_GOOD_M17 == 84);
    CHECK(TNC_STAT_RX_BAD_M17 == 85);
    CHECK(TNC_STAT_STAGE_M17 == 86);
    CHECK(TNC_STAT_SAFE_MODE == 58);
    CHECK(TNC_STAT_SAFE_ADDR == 73);
    CHECK(TNC_STAT_NORMAL_BLOCKS == 74);
    CHECK(TNC_STAT_NORMAL_UPTIME_MS == 77);
}

static void test_diag_ids_reported(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    diag_store_t d = make_store();
    g_k.safe_refused = 9u;
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, &d, 0, 0, g_out, 128);
    CHECK(value_of(n, TNC_STAT_SAFE_MODE) == 1u);
    CHECK(value_of(n, TNC_STAT_SAFE_REFUSED) == 9u);
    CHECK(value_of(n, TNC_STAT_BOOT_FAILS) == 3u);
    CHECK(value_of(n, TNC_STAT_SAFE_RESETS) == 2u);
    CHECK(value_of(n, TNC_STAT_NORMAL_INFO) == diag_info_word(&d.normal));
    CHECK(value_of(n, TNC_STAT_NORMAL_STAGES) == 0x1Fu);
    CHECK(value_of(n, TNC_STAT_NORMAL_PC) == 0x08001234u);
    CHECK(value_of(n, TNC_STAT_NORMAL_LR) == 0x08005678u);
    CHECK(value_of(n, TNC_STAT_NORMAL_CFSR) == 0x82u);
    CHECK(value_of(n, TNC_STAT_NORMAL_ADDR) == 0x20000010u);
    CHECK(value_of(n, TNC_STAT_SAFE_INFO) == diag_info_word(&d.safe));
    CHECK(value_of(n, TNC_STAT_SAFE_PC) == 0x0800AAAAu);
    CHECK(value_of(n, TNC_STAT_NORMAL_BLOCKS) == 812u);
    CHECK(value_of(n, TNC_STAT_NORMAL_CYCLES_MAX) == 250000u);
    CHECK(value_of(n, TNC_STAT_NORMAL_CYCLES_LAST) == 200000u);
    CHECK(value_of(n, TNC_STAT_NORMAL_UPTIME_MS) == 612u);
    CHECK(((diag_info_word(&d.normal) >> DIAG_INFO_CAUSE_SHIFT) & 0xFFu) == DIAG_CAUSE_IWDG);
    CHECK(((diag_info_word(&d.normal) >> DIAG_INFO_FAULT_SHIFT) & 0xFFu) == DIAG_FAULT_HARD);
}

static void test_diag_gauges_survive_reset(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    diag_store_t d = make_store();
    g_k.safe_refused = 5u;
    tnc_stats_reset(&t, &g_m, &g_k);
    g_k.safe_refused = 6u;
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, &d, 0, 0, g_out, 128);
    CHECK(value_of(n, TNC_STAT_NORMAL_PC) == 0x08001234u);
    CHECK(value_of(n, TNC_STAT_SAFE_MODE) == 1u);
    CHECK(value_of(n, TNC_STAT_NORMAL_BLOCKS) == 812u); /* a gauge: no baseline */
    CHECK(value_of(n, TNC_STAT_BOOT_FAILS) == 3u);
    CHECK(value_of(n, TNC_STAT_SAFE_REFUSED) == 1u);
}

static void test_diag_null_is_zero(void)
{
    tnc_stats_t t;
    tnc_stats_init(&t);
    memset(&g_m, 0, sizeof g_m);
    memset(&g_k, 0, sizeof g_k);
    /* dirty the stack with a non-NULL collect first: a skipped diag block would read garbage */
    diag_store_t d = make_store();
    (void)tnc_stats_collect(&t, &g_m, &g_k, &d, 0, 0, g_out, 128);
    memset(g_out, 0xA5, sizeof g_out);
    size_t n = tnc_stats_collect(&t, &g_m, &g_k, NULL, 0, 0, g_out, 128);
    for (unsigned id = TNC_STAT_SAFE_MODE; id < TNC_STAT_COUNT; id++) {
        CHECK(value_of(n, (uint8_t)id) == 0u);
    }
}

int main(void)
{
    test_ids_unique_and_count();
    test_values();
    test_reset_baseline();
    test_max_respected();
    test_stat_count();
    test_stage_gauges();
    test_diag_ids_reported();
    test_diag_gauges_survive_reset();
    test_diag_null_is_zero();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("all tnc_stats tests passed\n");
    return EXIT_SUCCESS;
}
