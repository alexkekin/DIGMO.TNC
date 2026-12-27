/* PC unit tests for the statistics command against the fake modem. */
#include "cmd_stats.h"
#include "digmo.h"
#include "fake_modem.h"
#include "kiss_hw.h"
#include "tnc_stat_ids.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

static const cmd_ctx_t CTX = {1000, 3000, 20000, 8000, 0};
static char g_out[8192];

static void read_back(FILE *f)
{
    fflush(f);
    rewind(f);
    size_t n = fread(g_out, 1, sizeof g_out - 1, f);
    g_out[n] = '\0';
}

static int fetch(fake_modem_t *fm, stat_rec_t *r, size_t *n)
{
    link_t l;
    link_init(&l, &fm->t, NULL);
    return stats_fetch(&l, &CTX, r, 128, n);
}

static int run(fake_modem_t *fm, const stats_opts_t *o)
{
    link_t l;
    FILE *f = tmpfile();
    link_init(&l, &fm->t, NULL);
    int rc = cmd_stats(&l, &CTX, f, o);
    read_back(f);
    fclose(f);
    return rc;
}

static void test_stats_two_frames(void)
{
    static fake_modem_t fm;
    stat_rec_t r[128];
    size_t n = 0;
    fake_modem_init(&fm);
    CHECK(fetch(&fm, r, &n) == 0);
    CHECK(n == TNC_STAT_COUNT - 1);
    for (size_t i = 0; i < n && i < TNC_STAT_COUNT - 1; i++) {
        CHECK(r[i].id == i + 1);
        CHECK(r[i].value == (i + 1 < TNC_STAT_SAFE_MODE ? (i + 1) * 10u : 0u));
    }
}

static void test_stats_escaped(void)
{
    static fake_modem_t fm;
    stat_rec_t r[128];
    size_t n = 0;
    fake_modem_init(&fm);
    fm.stats[7] = 0xDBC0C0DB;
    CHECK(fetch(&fm, r, &n) == 0);
    CHECK(n == TNC_STAT_COUNT - 1 && r[6].id == 7 && r[6].value == 0xDBC0C0DB);
}

static void test_stats_with_traffic(void)
{
    static fake_modem_t fm;
    stat_rec_t r[128];
    size_t n = 0;
    fake_modem_init(&fm);
    fm.data_between_replies = 3;
    CHECK(fetch(&fm, r, &n) == 0);
    CHECK(n == TNC_STAT_COUNT - 1);
}

static void test_stats_unknown_id(void)
{
    static fake_modem_t fm;
    stats_opts_t o = {0};
    fake_modem_init(&fm);
    fm.nstats = TNC_STAT_COUNT + 1;
    CHECK(run(&fm, &o) == 0);
    char want[16];
    snprintf(want, sizeof want, "id_%u", (unsigned)TNC_STAT_COUNT);
    CHECK(strstr(g_out, want) != NULL);
    snprintf(want, sizeof want, "id_%u", (unsigned)TNC_STAT_COUNT + 1u);
    CHECK(strstr(g_out, want) != NULL);
}

static void test_stats_old_firmware(void)
{
    static fake_modem_t fm;
    stat_rec_t r[128];
    size_t n = 0;
    stats_opts_t o = {0};
    fake_modem_init(&fm);
    fm.nstats = 40;
    CHECK(fetch(&fm, r, &n) == 0);
    CHECK(n == 40);
    fake_modem_init(&fm);
    fm.nstats = 40;
    CHECK(run(&fm, &o) == 0);
    CHECK(strstr(g_out, "frames_queued") == NULL);
    CHECK(strstr(g_out, "id_41") == NULL);
}

static void test_stats_format(void)
{
    static fake_modem_t fm;
    stats_opts_t o = {0};
    fake_modem_init(&fm);
    fm.stats_format = 2;
    CHECK(run(&fm, &o) == DIGMO_EXIT_FIRMWARE);
}

static void test_render_derived(void)
{
    stat_rec_t r[] = {{1, 3725}, {6, 16800}, {8, 16384}};
    FILE *f = tmpfile();
    stats_render(f, r, 3, NULL, 0, false);
    read_back(f);
    fclose(f);
    CHECK(strstr(g_out, "1:02:05") != NULL);
    CHECK(strstr(g_out, "10.0 % CPU") != NULL);
    CHECK(strstr(g_out, "50.0 % FS") != NULL);
    printf("--- render ---\n%s", g_out);
}

static void test_render_deltas(void)
{
    stat_rec_t prev[] = {{7, 5}, {8, 100}};
    stat_rec_t cur[] = {{7, 12}, {8, 200}};
    FILE *f = tmpfile();
    stats_render(f, cur, 2, prev, 2, false);
    read_back(f);
    fclose(f);
    CHECK(strstr(g_out, "+7") != NULL);
    CHECK(strchr(g_out, '+') == strstr(g_out, "+7"));
    f = tmpfile();
    stats_render(f, cur, 2, prev, 2, true);
    read_back(f);
    fclose(f);
    CHECK(strstr(g_out, "7 clipped 12\n") != NULL);
    CHECK(strchr(g_out, '+') == NULL);
}

static void test_watch_until_interrupt(void)
{
    static fake_modem_t fm;
    stats_opts_t o = {.watch_s = 1};
    fake_modem_init(&fm);
    fm.interrupt_at_ms = 2500;
    CHECK(run(&fm, &o) == 0);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STATS) >= 3);
    CHECK(strstr(g_out, "+0") != NULL);
}

static void test_reset(void)
{
    static fake_modem_t fm;
    stats_opts_t o = {.reset = true};
    fake_modem_init(&fm);
    CHECK(run(&fm, &o) == 0);
    CHECK(fm.nsent == 1);
    CHECK(fm.sent[0].cmd == KISS_CMD_SETHW && fm.sent[0].len == 2 &&
          fm.sent[0].data[0] == 0xC4 && fm.sent[0].data[1] == 0x02);
    CHECK(strstr(g_out, "statistics reset") != NULL);
}

int main(void)
{
    test_stats_two_frames();
    test_stats_escaped();
    test_stats_with_traffic();
    test_stats_unknown_id();
    test_stats_old_firmware();
    test_stats_format();
    test_render_derived();
    test_render_deltas();
    test_watch_until_interrupt();
    test_reset();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("test_cmd_stats: ok\n");
    return 0;
}
