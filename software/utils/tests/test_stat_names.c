/* PC unit tests for stat_names. */
#include "stat_names.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"
#include "tnc_stat_ids.h"

int main(void)
{
    const stat_info_t *s = stat_info(1);
    CHECK(s && strcmp(s->name, "uptime_s") == 0 && s->kind == STAT_GAUGE);
    s = stat_info(4);
    CHECK(s && strcmp(s->name, "load_overruns") == 0 && s->kind == STAT_COUNTER);
    s = stat_info(26);
    CHECK(s && strcmp(s->name, "stack_modem") == 0 && s->kind == STAT_GAUGE);
    s = stat_info(53);
    CHECK(s && strcmp(s->name, "adjust_silent") == 0 && s->kind == STAT_COUNTER);
    s = stat_info(TNC_STAT_DIGI_REPEATED);
    CHECK(s && strcmp(s->name, "digi_repeated") == 0 && s->kind == STAT_COUNTER);
    s = stat_info(TNC_STAT_DIGI_DUPES);
    CHECK(s && strcmp(s->name, "digi_dupes") == 0 && s->kind == STAT_COUNTER);
    s = stat_info(TNC_STAT_DIGI_DROP_FULL);
    CHECK(s && strcmp(s->name, "digi_drop_full") == 0 && s->kind == STAT_COUNTER);
    s = stat_info(TNC_STAT_HOST_BYTES_IGNORED);
    CHECK(s && strcmp(s->name, "host_bytes_ignored") == 0 && s->kind == STAT_COUNTER);
    {
        static const struct { int id; const char *name; int gauge; } d[] = {
            {TNC_STAT_SAFE_MODE, "safe_mode", 1}, {TNC_STAT_SAFE_REFUSED, "safe_refused", 0},
            {TNC_STAT_BOOT_FAILS, "boot_fails", 1}, {TNC_STAT_SAFE_RESETS, "safe_resets", 1},
            {TNC_STAT_NORMAL_INFO, "normal_info", 1}, {TNC_STAT_NORMAL_STAGES, "normal_stages", 1},
            {TNC_STAT_NORMAL_PC, "normal_pc", 1}, {TNC_STAT_NORMAL_LR, "normal_lr", 1},
            {TNC_STAT_NORMAL_CFSR, "normal_cfsr", 1}, {TNC_STAT_NORMAL_ADDR, "normal_addr", 1},
            {TNC_STAT_SAFE_INFO, "safe_info", 1}, {TNC_STAT_SAFE_STAGES, "safe_stages", 1},
            {TNC_STAT_SAFE_PC, "safe_pc", 1}, {TNC_STAT_SAFE_LR, "safe_lr", 1},
            {TNC_STAT_SAFE_CFSR, "safe_cfsr", 1}, {TNC_STAT_SAFE_ADDR, "safe_addr", 1},
            {TNC_STAT_NORMAL_BLOCKS, "normal_blocks", 1},
            {TNC_STAT_NORMAL_CYCLES_MAX, "normal_cycles_max", 1},
            {TNC_STAT_NORMAL_CYCLES_LAST, "normal_cycles_last", 1},
            {TNC_STAT_NORMAL_UPTIME_MS, "normal_uptime_ms", 1},
            {TNC_STAT_STAGE_BPF, "stage_bpf", 1},
            {TNC_STAT_STAGE_1200, "stage_1200", 1},
            {TNC_STAT_STAGE_300, "stage_300", 1},
            {TNC_STAT_RX_GOOD_9600, "rx_good_9600", 0},
            {TNC_STAT_RX_BAD_9600, "rx_bad_9600", 0},
            {TNC_STAT_STAGE_9600, "stage_9600", 1},
            {TNC_STAT_RX_GOOD_M17, "rx_good_m17", 0},
            {TNC_STAT_RX_BAD_M17, "rx_bad_m17", 0},
            {TNC_STAT_STAGE_M17, "stage_m17", 1},
            {TNC_STAT_RX_FX25_OK, "rx_fx25_ok", 0},
            {TNC_STAT_RX_FX25_ERR_BYTES, "rx_fx25_err_bytes", 0},
            {TNC_STAT_RX_FX25_BAD, "rx_fx25_bad", 0},
            {TNC_STAT_TX_FX25_SENT, "tx_fx25_sent", 0},
            {TNC_STAT_TX_FX25_FALLBACK, "tx_fx25_fallback", 0},
        };
        CHECK(TNC_STAT_SAFE_MODE == 58 && TNC_STAT_SAFE_ADDR == 73 && TNC_STAT_NORMAL_UPTIME_MS == 77);
        for (size_t i = 0; i < sizeof d / sizeof d[0]; i++) {
            s = stat_info((uint8_t)d[i].id);
            CHECK(s && strcmp(s->name, d[i].name) == 0 && (s->kind == STAT_GAUGE) == d[i].gauge);
        }
    }
    CHECK(stat_info(0) == NULL);
    CHECK(stat_info(TNC_STAT_COUNT) == NULL);
    CHECK(stat_info(255) == NULL);

    for (int id = 1; id < TNC_STAT_COUNT; id++) {
        const stat_info_t *a = stat_info((uint8_t)id);
        CHECK(a && a->name && a->name[0]);
        if (!a)
            continue;
        int gauge = id == 1 || id == 2 || id == 5 || id == 6 || id == 8 || id == 26 ||
                    id == 27 || id == 28 ||
                    (id >= TNC_STAT_SAFE_MODE && id != TNC_STAT_SAFE_REFUSED &&
                     id != TNC_STAT_RX_GOOD_9600 && id != TNC_STAT_RX_BAD_9600 &&
                     id != TNC_STAT_RX_GOOD_M17 && id != TNC_STAT_RX_BAD_M17 &&
                     id != TNC_STAT_BT_TX_SENT && id != TNC_STAT_BT_RX_BYTES &&
                     id != TNC_STAT_BT_DROP_FULL && id != TNC_STAT_BT_LINK_STALLS &&
                     id != TNC_STAT_BT_UART_ERRORS &&
                     id < TNC_STAT_RX_FX25_OK);
        CHECK((a->kind == STAT_GAUGE) == gauge);
        for (int j = id + 1; j < TNC_STAT_COUNT; j++) {
            const stat_info_t *b = stat_info((uint8_t)j);
            CHECK(!b || strcmp(a->name, b->name) != 0);
        }
    }

    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    printf("test_stat_names: all passed\n");
    return 0;
}
