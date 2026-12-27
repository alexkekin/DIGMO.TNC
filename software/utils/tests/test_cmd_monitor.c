/* PC unit tests for the monitor command against the fake modem. */
#include "cmd_monitor.h"
#include "digmo.h"
#include "fake_modem.h"
#include "kiss_hw.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

static char g_out[8192], g_log[8192];

static void ts_fixed(char out[13]) { strcpy(out, "12:00:00.000"); }
static void dt_fixed(char out[20]) { strcpy(out, "2026-12-04 10:00:00"); }

static void read_back(FILE *f, char *buf, size_t max)
{
    fflush(f);
    rewind(f);
    size_t n = fread(buf, 1, max - 1, f);
    buf[n] = '\0';
}

static size_t mk_ui(uint8_t *f, const char *info)
{
    static const char *calls[2] = {"APDR16", "R3ABC"};
    for (int a = 0; a < 2; a++) {
        for (int i = 0; i < 6; i++)
            f[a * 7 + i] = (uint8_t)((i < (int)strlen(calls[a]) ? calls[a][i] : ' ') << 1);
        f[a * 7 + 6] = (uint8_t)(0x60 | (a == 1 ? (9 << 1 | 1) : 0));
    }
    f[14] = 0x03;
    f[15] = 0xF0;
    memcpy(f + 16, info, strlen(info));
    return 16 + strlen(info);
}

static int run(fake_modem_t *fm, monitor_opts_t *o, FILE *log)
{
    static device_info_t dev;
    link_t l;
    FILE *f = tmpfile();
    link_init(&l, &fm->t, NULL);
    strcpy(dev.hw, "DIGMO.TNC.V.1.0");
    strcpy(dev.fw, KISS_HW_FW_VERSION);
    o->log = log;
    o->timestamp = ts_fixed;
    o->datetime = dt_fixed;
    o->port_name = "COM3";
    o->dev = &dev;
    int rc = cmd_monitor(&l, f, o);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    return rc;
}

static void test_monitor_ui(void)
{
    static fake_modem_t fm;
    uint8_t fr[64];
    size_t n = mk_ui(fr, "hello");
    fake_modem_init(&fm);
    fake_modem_push_data(&fm, 0, fr, n, 200);
    fm.interrupt_at_ms = 1000;
    monitor_opts_t o = {0};
    CHECK(run(&fm, &o, NULL) == 0);
    CHECK(strstr(g_out, "12:00:00.000 [rx] R3ABC-9>APDR16") != NULL);
    CHECK(strstr(g_out, "\n             hello\n") != NULL);
    CHECK(strstr(g_out, "frames: 1, undecodable 0\n") != NULL);
}

static void test_monitor_ignores_nonzero_port(void)
{
    static fake_modem_t fm;
    uint8_t fr[64];
    size_t n = mk_ui(fr, "x");
    fake_modem_init(&fm);
    fake_modem_push_data(&fm, 0, fr, n, 200);
    fake_modem_push_data(&fm, 1, fr, n, 300);
    fm.interrupt_at_ms = 1000;
    monitor_opts_t o = {0};
    CHECK(run(&fm, &o, NULL) == 0);
    CHECK(strstr(g_out, "[rx]") != NULL);
    CHECK(strstr(g_out, "frames: 1, undecodable 0\n") != NULL);
}

static void test_monitor_log_same_as_screen(void)
{
    static fake_modem_t fm;
    uint8_t fr[64];
    size_t n = mk_ui(fr, "hello");
    fake_modem_init(&fm);
    fake_modem_push_data(&fm, 0, fr, n, 200);
    fm.interrupt_at_ms = 1000;
    monitor_opts_t o = {0};
    FILE *log = tmpfile();
    CHECK(run(&fm, &o, log) == 0);
    read_back(log, g_log, sizeof g_log);
    fclose(log);
    const char *hdr = "=== digmo " DIGMO_VERSION
                      " monitor 2026-12-04 10:00:00 port COM3 hw DIGMO.TNC.V.1.0 fw "
                      KISS_HW_FW_VERSION " ===\n";
    CHECK(strncmp(g_log, hdr, strlen(hdr)) == 0);
    CHECK(strcmp(g_log + strlen(hdr), g_out) == 0);
}

static void test_monitor_undecodable(void)
{
    static fake_modem_t fm;
    const uint8_t junk[5] = {1, 2, 3, 4, 5};
    fake_modem_init(&fm);
    fake_modem_push_data(&fm, 0, junk, sizeof junk, 200);
    fm.interrupt_at_ms = 1000;
    monitor_opts_t o = {0};
    CHECK(run(&fm, &o, NULL) == 0);
    CHECK(strstr(g_out, "12:00:00.000 [rx] undecodable len=5\n") != NULL);
    CHECK(strstr(g_out, "0000  01 02 03 04 05") != NULL);
    CHECK(strstr(g_out, "frames: 0, undecodable 1\n") != NULL);
}

static void test_monitor_hex(void)
{
    static fake_modem_t fm;
    uint8_t fr[64];
    size_t n = mk_ui(fr, "hello");
    fake_modem_init(&fm);
    fake_modem_push_data(&fm, 0, fr, n, 200);
    fm.interrupt_at_ms = 1000;
    monitor_opts_t o = {.hex = true};
    CHECK(run(&fm, &o, NULL) == 0);
    CHECK(strstr(g_out, "             hello\n             0000  ") != NULL);
}

static void hw_run(bool all)
{
    static fake_modem_t fm;
    link_t l;
    const uint8_t req[1] = {KISS_HW_GET_API_VERSION};
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    /* the fake answers a request with a SetHardware frame, which the monitor then sees */
    CHECK(link_send_hw(&l, 0, req, 1) == LINK_OK);
    fm.interrupt_at_ms = 1000;
    monitor_opts_t o = {.all = all};
    CHECK(run(&fm, &o, NULL) == 0);
}

static void test_monitor_all_shows_hw(void)
{
    hw_run(true);
    CHECK(strstr(g_out, "12:00:00.000 [hw]   ") != NULL);
    hw_run(false);
    CHECK(strstr(g_out, "[hw]") == NULL);
}

static void test_monitor_io_error(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.fail_read_at_ms = 500;
    monitor_opts_t o = {0};
    CHECK(run(&fm, &o, NULL) == 2);
    CHECK(strstr(g_out, "frames: 0, undecodable 0\n") != NULL);
}

static void test_monitor_log_write_error(void)
{
    static fake_modem_t fm;
    uint8_t fr[64];
    size_t n = mk_ui(fr, "hello");
    FILE *log = fopen("/dev/full", "w"); /* every write fails with ENOSPC */
    CHECK(log != NULL);
    if (!log)
        return;
    fake_modem_init(&fm);
    fake_modem_push_data(&fm, 0, fr, n, 200);
    fm.interrupt_at_ms = 5000;
    monitor_opts_t o = {0};
    CHECK(run(&fm, &o, log) == DIGMO_EXIT_FILE);
    CHECK(fm.now < 5000); /* stopped at the failed write, not at Ctrl+C */
    fclose(log);
}

int main(void)
{
    test_monitor_ui();
    test_monitor_ignores_nonzero_port();
    test_monitor_log_same_as_screen();
    test_monitor_undecodable();
    test_monitor_hex();
    test_monitor_all_shows_hw();
    test_monitor_io_error();
    test_monitor_log_write_error();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("all passed\n");
    return 0;
}
