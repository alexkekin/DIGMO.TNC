/* PC unit tests for the settings commands against the fake modem. */
#include "cmd_settings.h"
#include "digmo.h"
#include "fake_modem.h"
#include "kiss_hw.h"
#include "diag_ids.h"
#include "tnc_stat_ids.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

static const cmd_ctx_t CTX = {1000, 3000, 20000, 8000, 0};

static void read_back(FILE *f, char *buf, size_t max)
{
    fflush(f);
    rewind(f);
    size_t n = fread(buf, 1, max - 1, f);
    buf[n] = '\0';
}

static char g_out[4096];

static int run_get(fake_modem_t *fm, bool verbose)
{
    link_t l;
    FILE *f = tmpfile();
    link_init(&l, &fm->t, NULL);
    int rc = cmd_get(&l, &CTX, f, verbose);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    return rc;
}

static void test_get_prints_all(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    CHECK(run_get(&fm, false) == 0);
    CHECK(strstr(g_out, "modem") != NULL);
    CHECK(strstr(g_out, "1200 (AFSK 1200)") != NULL);
    CHECK(strstr(g_out, "input-gain") != NULL);
    CHECK(strstr(g_out, "0 (x-1)") != NULL);
    CHECK(strstr(g_out, "output-gain") != NULL);
    CHECK(strstr(g_out, "255 (0.0 dB)") != NULL);
    const char *row = strstr(g_out, "txdelay");
    CHECK(row != NULL);
    if (row) {
        const char *a = strstr(row, "500 ms");
        CHECK(a != NULL);
        CHECK(a && strstr(a + 1, "500 ms") == NULL); /* single column (port 0 only) */
    }
    CHECK(strstr(g_out, "port 1") == NULL);
    printf("--- get ---\n%s", g_out);
}

static void test_get_escaped_values(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.output_gain = 192;
    fm.kiss[0].persist = 0xDB;
    CHECK(run_get(&fm, false) == 0);
    CHECK(strstr(g_out, "192 (-6.3 dB)") != NULL);
    CHECK(strstr(g_out, "219") != NULL);
}

static void test_get_with_traffic(void)
{
    static fake_modem_t fm;
    static char first[4096];
    fake_modem_init(&fm);
    CHECK(run_get(&fm, false) == 0);
    strcpy(first, g_out);
    fake_modem_init(&fm);
    fm.data_between_replies = 2;
    CHECK(run_get(&fm, false) == 0);
    CHECK(strcmp(first, g_out) == 0);
}

static void test_get_verbose(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    CHECK(run_get(&fm, true) == 0);
    CHECK(strstr(g_out, "input-twist min") != NULL);
}

static int run_set(fake_modem_t *fm, int argc, char **argv)
{
    link_t l;
    FILE *f = tmpfile();
    link_init(&l, &fm->t, NULL);
    int rc = cmd_set(&l, &CTX, f, argc, argv);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    return rc;
}

static void test_set_sends_and_reads_back(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    char *argv[] = {"input-gain=3", "txdelay=300ms", "input-twist=-2"};
    CHECK(run_set(&fm, 3, argv) == 0);
    int found = 0;
    for (int i = 0; i < fm.nsent; i++) {
        const link_frame_t *f = &fm.sent[i];
        if (f->cmd == KISS_CMD_SETHW && f->len == 3 && f->data[0] == 0x02 && f->data[1] == 0 &&
            f->data[2] == 3) {
            found++;
        }
    }
    CHECK(found == 1);
    CHECK(fake_modem_count_sent(&fm, 1, 30) == 1);
    CHECK(fm.input_gain == 3);
    CHECK(fm.input_twist == -2);
    CHECK(fm.kiss[0].txdelay == 30);
    CHECK(strstr(g_out, "3 (x-15)") != NULL);
    CHECK(strstr(g_out, "Changed in RAM only; run 'digmo save' to keep.") != NULL);
    CHECK(strstr(g_out, "<- asked") == NULL);
}

static void test_set_invalid_sends_nothing(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    char *argv[] = {"input-gain=3", "output-gain=999"};
    CHECK(run_set(&fm, 2, argv) == DIGMO_EXIT_USAGE);
    CHECK(fm.nsent == 0);
}

static void test_set_port_suffix_rejected(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    char *argv0[] = {"txdelay.0=300ms"};
    CHECK(run_set(&fm, 1, argv0) == DIGMO_EXIT_USAGE);
    CHECK(fm.nsent == 0);
    char *argv1[] = {"txdelay.1=300ms"};
    CHECK(run_set(&fm, 1, argv1) == DIGMO_EXIT_USAGE);
    CHECK(fm.nsent == 0);
}

static void test_set_modem(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    char *to300[] = {"modem=300"};
    CHECK(run_set(&fm, 1, to300) == 0);
    CHECK(fm.modem_type == KISS_HW_MODEM_300);
    int found = 0;
    for (int i = 0; i < fm.nsent; i++) {
        const link_frame_t *f = &fm.sent[i];
        if (f->cmd == KISS_CMD_SETHW && f->len == 3 && f->data[0] == KISS_HW_EXTENDED &&
            f->data[1] == KISS_HW_EXT_SET_MODEM_TYPE && f->data[2] == KISS_HW_MODEM_300) {
            found++;
        }
    }
    CHECK(found == 1);
    CHECK(strstr(g_out, "300 (AFSK 300)") != NULL);
    CHECK(strstr(g_out, "<- asked") == NULL);

    char *to9600[] = {"modem=9600"};
    CHECK(run_set(&fm, 1, to9600) == 0);
    CHECK(fm.modem_type == KISS_HW_MODEM_9600);
    CHECK(strstr(g_out, "9600 (FSK 9600 G3RUH)") != NULL);

    char *tom17[] = {"modem=m17", "m17-can=7", "m17-tx-invert=on"};
    CHECK(run_set(&fm, 3, tom17) == 0);
    CHECK(fm.modem_type == KISS_HW_MODEM_M17);
    CHECK(fm.m17_can == 7 && fm.m17_tx_invert == 1);
    CHECK(strstr(g_out, "m17 (M17 Packet)") != NULL);
    CHECK(strstr(g_out, "m17-can      7") != NULL);
    CHECK(strstr(g_out, "m17-tx-invert on") != NULL);

    /* Setting only m17-can preserves m17-tx-invert. */
    char *can_only[] = {"m17-can=3"};
    CHECK(run_set(&fm, 1, can_only) == 0);
    CHECK(fm.m17_can == 3 && fm.m17_tx_invert == 1);
    CHECK(strstr(g_out, "m17-can      3") != NULL);
    CHECK(strstr(g_out, "m17-tx-invert on") != NULL);

    char *to1200[] = {"modem=1200"};
    CHECK(run_set(&fm, 1, to1200) == 0);
    CHECK(fm.modem_type == KISS_HW_MODEM_1200);
    CHECK(strstr(g_out, "1200 (AFSK 1200)") != NULL);

    int before = fm.nsent;
    char *bad[] = {"modem=4800"};
    CHECK(run_set(&fm, 1, bad) == DIGMO_EXIT_USAGE);
    CHECK(fm.nsent == before);
}

static void test_set_reports_mismatch(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.clamp_gain_max = 2;
    char *argv[] = {"input-gain=3"};
    CHECK(run_set(&fm, 1, argv) == 0);
    CHECK(strstr(g_out, "<- asked 3") != NULL);
    printf("--- set mismatch ---\n%s", g_out);
}

static void test_save_ok(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_save(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    CHECK(strstr(g_out, "saved") != NULL);
    fclose(f);
}

static void test_save_interrupted(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.save_fails = true; /* no confirmation: the wait runs until Ctrl+C */
    fm.interrupt_at_ms = 500;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_save(&l, &CTX, f) == DIGMO_EXIT_TIMEOUT);
    read_back(f, g_out, sizeof g_out);
    CHECK(strstr(g_out, "interrupted; the modem saves on its own when the channel is idle") != NULL);
    CHECK(l.explained);
    CHECK(fm.now < 3000);
    fclose(f);
}

static void test_save_timeout(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.save_fails = true;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_save(&l, &CTX, f) == DIGMO_EXIT_TIMEOUT);
    read_back(f, g_out, sizeof g_out);
    CHECK(strstr(g_out, "52") != NULL);
    CHECK(strstr(g_out, "save_errors") != NULL);
    CHECK(strstr(g_out, "hw_ops_dropped") != NULL);
    fclose(f);
}

static void test_reset_rx(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_reset_rx(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    CHECK(strstr(g_out, "receiver re-initialised") != NULL);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_RESET) == 1);
    fclose(f);
}

static void test_info(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    CHECK(strstr(g_out, "DIGMO.TNC.V.1.0") != NULL);
    CHECK(strstr(g_out, KISS_HW_FW_VERSION) != NULL);
    CHECK(strstr(g_out, "0123456789ABCDEF01234567") != NULL);
    CHECK(strstr(g_out, "Modem          AFSK 1200") != NULL);
    CHECK(strstr(g_out, "Supported      AFSK 1200, AFSK 300, FSK 9600, M17 Packet") != NULL);
    CHECK(strstr(g_out, "Port 1") == NULL);
    CHECK(strstr(g_out, "2.1") != NULL);
    CHECK(strstr(g_out, "0x0806 (eeprom-save, input-auto-adjust, firmware-version)") != NULL);
    printf("--- info ---\n%s", g_out);
    fclose(f);
}

static int sent_digi(const fake_modem_t *fm, const char *text)
{
    int c = 0;
    size_t n = strlen(text);
    for (int i = 0; i < fm->nsent; i++) {
        const link_frame_t *f = &fm->sent[i];
        if (f->cmd == KISS_CMD_SETHW && f->len == 2 + n && f->data[0] == KISS_HW_DIGI &&
            f->data[1] == KISS_HW_DIGI_SET_CALL && memcmp(&f->data[2], text, n) == 0) {
            c++;
        }
    }
    return c;
}

static void test_set_ptt(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    char *argv[] = {"ptt=multiplex"};
    CHECK(run_set(&fm, 1, argv) == 0);
    CHECK(fm.ptt == 1);
    CHECK(fm.nsent >= 1 && fm.sent[0].len == 2 && fm.sent[0].data[0] == 0x4F &&
          fm.sent[0].data[1] == 1);
    CHECK(strstr(g_out, "ptt          multiplex") != NULL);
    char *back[] = {"ptt=simplex"};
    CHECK(run_set(&fm, 1, back) == 0);
    CHECK(fm.ptt == 0);
    CHECK(strstr(g_out, "ptt          simplex") != NULL);
    char *bad[] = {"ptt=both"};
    int before = fm.nsent;
    CHECK(run_set(&fm, 1, bad) == DIGMO_EXIT_USAGE);
    CHECK(fm.nsent == before);
}

static void test_set_digi_call(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    char *argv[] = {"digi-call=n0call-1"};
    CHECK(run_set(&fm, 1, argv) == 0);
    CHECK(sent_digi(&fm, "N0CALL-1") == 1);
    CHECK(strcmp(fm.digi_call, "N0CALL-1") == 0);
    CHECK(strstr(g_out, "digi-call    N0CALL-1") != NULL);
    char *clear[] = {"digi-call=none"};
    CHECK(run_set(&fm, 1, clear) == 0);
    CHECK(sent_digi(&fm, "") == 1);
    CHECK(fm.digi_call[0] == '\0');
    CHECK(strstr(g_out, "digi-call    none") != NULL);
}

static void test_set_digi_call_none_case(void)
{
    static const char *const none[] = { "digi-call=NONE", "digi-call=None" };
    for (size_t i = 0; i < 2; i++) {
        static fake_modem_t fm;
        fake_modem_init(&fm);
        char *argv[] = { (char *)none[i] };
        CHECK(run_set(&fm, 1, argv) == 0);
        CHECK(sent_digi(&fm, "") == 1);
        CHECK(fm.digi_call[0] == '\0');
    }
}

static void test_set_digi_call_alias(void)
{
    static const char *const bad[] = { "digi-call=WIDE1-1", "digi-call=wide2", "digi-call=TRACE", "digi-call=relay-1" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        static fake_modem_t fm;
        fake_modem_init(&fm);
        char *argv[] = { (char *)bad[i] };
        CHECK(run_set(&fm, 1, argv) == DIGMO_EXIT_USAGE);
        CHECK(fm.nsent == 0);
    }
}

static void test_set_digi_call_rejected(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.digi_reject = true;
    char *argv[] = {"digi-call=N0CALL"};
    CHECK(run_set(&fm, 1, argv) == DIGMO_EXIT_USAGE);
    CHECK(strstr(g_out, "rejected") != NULL);
}

static void test_set_digi_call_bad_text(void)
{
    static const char *bad[] = {"digi-call=", "digi-call=TOOLONGCALL", "digi-call=N0CALL-16",
                                "digi-call=N0 CALL", "digi-call=N0CALL-"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        static fake_modem_t fm;
        fake_modem_init(&fm);
        char *argv[] = {"input-gain=2", (char *)bad[i]};
        CHECK(run_set(&fm, 2, argv) == DIGMO_EXIT_USAGE);
        CHECK(fm.nsent == 0);
    }
}

static void test_get_digi_and_ptt(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.ptt = 1;
    strcpy(fm.digi_call, "N0CALL-1");
    CHECK(run_get(&fm, false) == 0);
    CHECK(strstr(g_out, "ptt          multiplex") != NULL);
    CHECK(strstr(g_out, "digi-call    N0CALL-1") != NULL);
    fm.digi_call[0] = '\0';
    CHECK(run_get(&fm, false) == 0);
    CHECK(strstr(g_out, "digi-call    none") != NULL);
}

static void test_info_digi(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f;
    fake_modem_init(&fm);
    fm.digi_jumper = true;
    f = tmpfile();
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "PTT            simplex") != NULL);
    CHECK(strstr(g_out, "Digipeater     none") != NULL);
    CHECK(strstr(g_out, "Digipeater enabled, no callsign saved") != NULL);
    strcpy(fm.digi_call, "N0CALL");
    f = tmpfile();
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "Digipeater     N0CALL") != NULL);
    CHECK(strstr(g_out, "jumper closed") == NULL);
}

static void set_info(fake_modem_t *fm, unsigned cause, unsigned fault, unsigned wd)
{
    fm->stats[TNC_STAT_NORMAL_INFO] = cause << DIAG_INFO_CAUSE_SHIFT | fault << DIAG_INFO_FAULT_SHIFT |
                                      wd << DIAG_INFO_WD_SHIFT;
}

static void test_info_safe_mode(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    fm.stats[TNC_STAT_BOOT_FAILS] = 3;
    set_info(&fm, DIAG_CAUSE_IWDG, DIAG_FAULT_WATCHDOG, 2);
    fm.stats[TNC_STAT_NORMAL_STAGES] = DIAG_STAGE_CLOCKS | DIAG_STAGE_PERIPH |
                                       DIAG_STAGE_SCHEDULER | DIAG_STAGE_USB;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "SAFE MODE") != NULL);
    CHECK(strstr(g_out, "failed 3 times") != NULL);
    CHECK(strstr(g_out, "watchdog (reset by iwdg)") != NULL);
    CHECK(strstr(g_out, "reached: clocks periph scheduler usb") != NULL);
    CHECK(strstr(g_out, "watchdog mask 0x2 (checked in: io; missing: modem)") != NULL);
    CHECK(strstr(g_out, "Power off to leave safe mode") != NULL);
    CHECK(strstr(g_out, "DIGMO.TNC.V.1.0") != NULL);
    printf("--- info (safe mode) ---\n%s", g_out);
}

static void test_info_safe_record_watchdog(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    fm.stats[TNC_STAT_BOOT_FAILS] = 3;
    fm.stats[TNC_STAT_SAFE_RESETS] = 2;
    set_info(&fm, DIAG_CAUSE_IWDG, DIAG_FAULT_WATCHDOG, 0);
    /* safe-mode record: only io is required, and it checked in */
    fm.stats[TNC_STAT_SAFE_INFO] = DIAG_CAUSE_SOFTWARE << DIAG_INFO_CAUSE_SHIFT |
                                   DIAG_FAULT_NMI << DIAG_INFO_FAULT_SHIFT |
                                   2u << DIAG_INFO_WD_SHIFT;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "watchdog mask 0x0 (checked in: none; missing: modem io)") != NULL);
    CHECK(strstr(g_out, "last: nmi (reset by software)") != NULL);
    /* an NMI record: the mask only, no task names */
    CHECK(strstr(g_out, "watchdog mask 0x2 (checked in: io; missing: none)") == NULL);
    CHECK(strstr(g_out, "watchdog mask 0x2") != NULL);
}

static void test_info_normal_no_banner(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "SAFE MODE") == NULL);
    CHECK(strstr(g_out, "Last") == NULL);
}

static void test_info_crash_after_start(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    set_info(&fm, DIAG_CAUSE_SOFTWARE, DIAG_FAULT_HARD, 0);
    fm.stats[TNC_STAT_NORMAL_STAGES] = 0x3FFu;
    fm.stats[TNC_STAT_NORMAL_PC] = 0x08001234u;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "SAFE MODE") == NULL);
    CHECK(strstr(g_out, "hard-fault (reset by software)") != NULL);
    CHECK(strstr(g_out, "pc 0x08001234") != NULL);
    CHECK(strstr(g_out, "watchdog mask 0x0") != NULL);
    CHECK(strstr(g_out, "missing") == NULL);
}

static void test_info_load_probe(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    fm.stats[TNC_STAT_BOOT_FAILS] = 3;
    set_info(&fm, DIAG_CAUSE_IWDG, DIAG_FAULT_WATCHDOG, 0);
    fm.stats[TNC_STAT_NORMAL_BLOCKS] = 812u;
    fm.stats[TNC_STAT_NORMAL_CYCLES_MAX] = 250000u;
    fm.stats[TNC_STAT_NORMAL_CYCLES_LAST] = 200000u;
    fm.stats[TNC_STAT_NORMAL_UPTIME_MS] = 612u;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "modem load: 812 blocks, cycles per block last 200000 (119%) "
                        "max 250000 (148%) of 168000; io last ran at 612 ms") != NULL);
    printf("--- info (load probe) ---\n%s", g_out);

    /* firmware before the probe (ids up to 73): no load line */
    fake_modem_init(&fm);
    fm.nstats = 73;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    f = tmpfile();
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "SAFE MODE") != NULL);
    CHECK(strstr(g_out, "modem load") == NULL);
}

static void test_info_old_firmware(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.no_stats = true; /* an old firmware does not know C4 01 */
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "Hardware       DIGMO.TNC.V.1.0") != NULL);
    CHECK(strstr(g_out, "Firmware       ") != NULL);
    CHECK(strstr(g_out, "SAFE MODE") == NULL);
}

static void test_info_safe_resets(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    fm.stats[TNC_STAT_BOOT_FAILS] = 3;
    fm.stats[TNC_STAT_SAFE_RESETS] = 2;
    fm.stats[TNC_STAT_SAFE_INFO] = DIAG_CAUSE_PIN << DIAG_INFO_CAUSE_SHIFT |
                                   DIAG_FAULT_BUS << DIAG_INFO_FAULT_SHIFT;
    fm.stats[TNC_STAT_SAFE_PC] = 0x08002468u;
    fm.stats[TNC_STAT_SAFE_LR] = 0x08001357u;
    fm.stats[TNC_STAT_SAFE_CFSR] = 0x00000200u;
    fm.stats[TNC_STAT_SAFE_ADDR] = 0x20001000u;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_info(&l, &CTX, f) == 0);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "Safe-mode resets: 2, last: bus-fault (reset by pin), pc 0x08002468  "
                        "lr 0x08001357  cfsr 0x00000200  addr 0x20001000") != NULL);
}

static void test_save_timeout_safe_hint(void)
{
    static fake_modem_t fm;
    link_t l;
    FILE *f = tmpfile();
    fake_modem_init(&fm);
    fm.save_fails = true;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    link_init(&l, &fm.t, NULL);
    CHECK(cmd_save(&l, &CTX, f) == DIGMO_EXIT_TIMEOUT);
    read_back(f, g_out, sizeof g_out);
    fclose(f);
    CHECK(strstr(g_out, "not available in safe mode (see digmo info)") != NULL);
}

static void test_get_legacy_without_m17(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.no_m17 = true;
    CHECK(run_get(&fm, false) == 0);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_M17) == 0);
    CHECK(strstr(g_out, "m17-can") == NULL);
    CHECK(strstr(g_out, "1200 (AFSK 1200)") != NULL);
}

int main(void)
{
    test_get_prints_all();
    test_get_legacy_without_m17();
    test_get_escaped_values();
    test_get_with_traffic();
    test_get_verbose();
    test_set_sends_and_reads_back();
    test_set_invalid_sends_nothing();
    test_set_port_suffix_rejected();
    test_set_modem();
    test_set_reports_mismatch();
    test_save_ok();
    test_save_interrupted();
    test_save_timeout();
    test_reset_rx();
    test_info();
    test_set_ptt();
    test_set_digi_call();
    test_set_digi_call_none_case();
    test_set_digi_call_alias();
    test_set_digi_call_rejected();
    test_set_digi_call_bad_text();
    test_get_digi_and_ptt();
    test_info_digi();
    test_info_safe_mode();
    test_info_safe_record_watchdog();
    test_info_normal_no_banner();
    test_info_crash_after_start();
    test_info_load_probe();
    test_info_old_firmware();
    test_info_safe_resets();
    test_save_timeout_safe_hint();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_cmd_settings: OK\n");
    return 0;
}
