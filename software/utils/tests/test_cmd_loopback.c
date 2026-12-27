/* PC unit tests for the loopback command against the fake modem. */
#include "cmd_loopback.h"
#include "digmo.h"
#include "fake_modem.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "tnc_stat_ids.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

static const cmd_ctx_t CTX = {1000, 10000, 20000, 8000, 0};
static char g_out[2048];
static int g_rc;

static void run(fake_modem_t *fm, uint8_t mode, uint8_t count)
{
    link_t l;
    FILE *f = tmpfile();
    link_init(&l, &fm->t, NULL);
    g_rc = cmd_loopback(&l, &CTX, f, mode, count);
    fflush(f);
    rewind(f);
    size_t n = fread(g_out, 1, sizeof g_out - 1, f);
    g_out[n] = '\0';
    fclose(f);
}

static void set_reply(fake_modem_t *fm, uint8_t s, uint8_t sent, uint8_t ok, uint8_t bad,
                      uint8_t lost, uint8_t over)
{
    const uint8_t r[6] = {s, sent, ok, bad, lost, over};
    memcpy(fm->loopback_reply, r, sizeof r);
}

static void test_ok(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    set_reply(&fm, 0, 10, 10, 0, 0, 0);
    run(&fm, 0, 10);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "loopback 1200 internal: sent 10, ok 10, bad 0, lost 0, overruns 0\n") !=
          NULL);
    CHECK(fm.nsent >= 2);
    const link_frame_t *s = &fm.sent[fm.nsent - 1];
    CHECK(s->port == 0 && s->len == 4 && s->data[0] == KISS_HW_LOOPBACK &&
          s->data[1] == KISS_HW_LOOPBACK_START && s->data[2] == 0 && s->data[3] == 10);
}

static void test_pins_300(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.modem_type = KISS_HW_MODEM_300;
    set_reply(&fm, 0, 2, 2, 0, 0, 0);
    run(&fm, 1, 2);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "loopback 300 pins: sent 2, ok 2") != NULL);
    CHECK(fm.sent[fm.nsent - 1].port == 0);
}

static void test_internal_9600(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.modem_type = KISS_HW_MODEM_9600;
    set_reply(&fm, 0, 5, 5, 0, 0, 0);
    run(&fm, 0, 5);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "loopback 9600 internal: sent 5, ok 5, bad 0, lost 0, overruns 0\n") != NULL);
    CHECK(fm.sent[fm.nsent - 1].port == 0);
}

static void test_internal_m17(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.modem_type = KISS_HW_MODEM_M17;
    set_reply(&fm, 0, 5, 5, 0, 0, 0);
    run(&fm, 0, 5);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "loopback m17 internal: sent 5, ok 5, bad 0, lost 0, overruns 0\n") != NULL);
    CHECK(fm.sent[fm.nsent - 1].port == 0);
}

static void test_failed(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    set_reply(&fm, 0, 10, 8, 1, 1, 0);
    run(&fm, 0, 10);
    CHECK(g_rc == DIGMO_EXIT_TEST);
    CHECK(strstr(g_out, "sent 10, ok 8, bad 1, lost 1") != NULL);
}

static void test_overruns_fail(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    set_reply(&fm, 0, 10, 10, 0, 0, 1);
    run(&fm, 0, 10);
    CHECK(g_rc == DIGMO_EXIT_TEST);
    CHECK(strstr(g_out, "overruns 1") != NULL);
}

static void test_busy(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    set_reply(&fm, 2, 0, 0, 0, 0, 0);
    run(&fm, 0, 1);
    CHECK(g_rc == DIGMO_EXIT_TEST);
    CHECK(strstr(g_out, "loopback rejected: modem busy") != NULL);
}

static void test_bad_args(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    set_reply(&fm, 3, 0, 0, 0, 0, 0);
    run(&fm, 0, 1);
    CHECK(g_rc == DIGMO_EXIT_TEST);
    CHECK(strstr(g_out, "loopback rejected: bad arguments") != NULL);
}

static void test_unknown_status(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    set_reply(&fm, 4, 0, 0, 0, 0, 0);
    run(&fm, 0, 1);
    CHECK(g_rc == DIGMO_EXIT_FIRMWARE);
    CHECK(strstr(g_out, "loopback 1200") == NULL);
}

static void test_timeout_safe_hint(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.loopback_silent = true;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    run(&fm, 0, 1);
    CHECK(g_rc == DIGMO_EXIT_TIMEOUT);
    CHECK(strstr(g_out, "not available in safe mode (see digmo info)") != NULL);
    CHECK(fm.now >= 1 * (2734 + 5600) + 2000); /* waited the full computed timeout */
}

static void test_timeout_plain(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.modem_type = KISS_HW_MODEM_300;
    fm.loopback_silent = true;
    run(&fm, 0, 1);
    CHECK(g_rc == DIGMO_EXIT_TIMEOUT);
    CHECK(strstr(g_out, "safe mode") == NULL);
    CHECK(fm.now >= 10937 + 5600 + 2000);
}

static void test_interrupt_sends_stop(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.loopback_silent = true;
    set_reply(&fm, 0, 4, 4, 0, 0, 0);
    fm.interrupt_at_ms = 3000;
    run(&fm, 0, 20);
    CHECK(g_rc == 0);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_LOOPBACK) == 2);
    CHECK(fm.sent[fm.nsent - 1].data[1] == KISS_HW_LOOPBACK_STOP);
    CHECK(strstr(g_out, "loopback 1200 internal: sent 4, ok 4, bad 0, lost 0, overruns 0 (stopped)") !=
          NULL);
    CHECK(digmo_interrupted != 0);
}

int main(void)
{
    test_ok();
    test_pins_300();
    test_internal_9600();
    test_internal_m17();
    test_failed();
    test_overruns_fail();
    test_busy();
    test_bad_args();
    test_unknown_status();
    test_timeout_safe_hint();
    test_timeout_plain();
    test_interrupt_sends_stop();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_cmd_loopback: OK\n");
    return 0;
}
