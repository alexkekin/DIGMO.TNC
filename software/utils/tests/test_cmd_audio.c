/* PC unit tests for the level, adjust, twist and tone commands against the fake modem. */
#include "cmd_audio.h"
#include "digmo.h"
#include "fake_modem.h"
#include "kiss_hw.h"
#include "tnc_stat_ids.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

static const cmd_ctx_t CTX = {1000, 10000, 20000, 8000, 0};
static char g_out[8192];
static int g_rc;

static void read_back(FILE *f)
{
    fflush(f);
    rewind(f);
    size_t n = fread(g_out, 1, sizeof g_out - 1, f);
    g_out[n] = '\0';
}

typedef enum { RUN_LEVEL, RUN_STREAM, RUN_ADJUST, RUN_TWIST, RUN_TONE } what_t;

static void run(fake_modem_t *fm, what_t w, tone_t tone, int time_s)
{
    link_t l;
    FILE *f = tmpfile();
    link_init(&l, &fm->t, NULL);
    switch (w) {
    case RUN_LEVEL:  g_rc = cmd_level(&l, &CTX, f, false); break;
    case RUN_STREAM: g_rc = cmd_level(&l, &CTX, f, true); break;
    case RUN_ADJUST: g_rc = cmd_adjust(&l, &CTX, f); break;
    case RUN_TWIST:  g_rc = cmd_twist(&l, &CTX, f); break;
    case RUN_TONE:   g_rc = cmd_tone(&l, &CTX, f, tone, time_s); break;
    }
    read_back(f);
    fclose(f);
}

static int lines(const char *s, const char *needle)
{
    int n = 0;
    for (; (s = strstr(s, needle)) != NULL; s += strlen(needle)) {
        n++;
    }
    return n;
}

static const link_frame_t *last_sent(const fake_modem_t *fm)
{
    return &fm->sent[fm->nsent - 1];
}

static void test_level_poll(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    run(&fm, RUN_LEVEL, TONE_MARK, 0);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "Vpp 50.0 % FS (-6.0 dBFS)  avg 32768  min 16384  max 49144") != NULL);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_POLL_INPUT_LEVEL) == 1);
    printf("--- level ---\n%s", g_out);
}

static void test_stream_interrupt_sends_stop(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.interrupt_at_ms = 350;
    run(&fm, RUN_STREAM, TONE_MARK, 0);
    CHECK(g_rc == 0);
    CHECK(lines(g_out, "Vpp") >= 3);
    CHECK(fm.nsent >= 2);
    CHECK(last_sent(&fm)->cmd == KISS_CMD_SETHW && last_sent(&fm)->len == 1 &&
          last_sent(&fm)->data[0] == KISS_HW_GET_INPUT_GAIN);
    printf("--- stream ---\n%s", g_out);
}

static void test_stream_timeout_sends_stop(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.mute = true; /* no level frames at all */
    run(&fm, RUN_STREAM, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_GET_INPUT_GAIN) == 1);
}

static void test_adjust_ok(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.input_gain = 1;
    fm.adjust_result = 3;
    run(&fm, RUN_ADJUST, TONE_MARK, 0);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "input gain 1 -> 3") != NULL);
    CHECK(strstr(g_out, "saved") != NULL);
    printf("--- adjust ---\n%s", g_out);
}

static void test_adjust_unchanged(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.input_gain = 2;
    fm.adjust_result = 2;
    run(&fm, RUN_ADJUST, TONE_MARK, 0);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "unchanged (silent input? see stats adjust_silent)") != NULL);
}

static void test_adjust_no_reply(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.adjust_result = -1;
    run(&fm, RUN_ADJUST, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "25") != NULL && strstr(g_out, "53") != NULL &&
          strstr(g_out, "47") != NULL);
    printf("--- adjust no reply ---\n%s", g_out);
}

static void test_adjust_timeout_safe_hint(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.adjust_result = -1;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    run(&fm, RUN_ADJUST, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "not available in safe mode (see digmo info)") != NULL);
    CHECK(strstr(g_out, "adjust_ignored") == NULL);
}

static void test_twist_timeout_safe_hint(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.no_twist = true;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    run(&fm, RUN_TWIST, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "not available in safe mode (see digmo info)") != NULL);
}

static void test_twist_timeout_normal(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.no_twist = true;
    run(&fm, RUN_TWIST, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "safe mode") == NULL);
}

static void test_level_timeout_safe_hint(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.no_level = true;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    run(&fm, RUN_LEVEL, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "not available in safe mode (see digmo info)") != NULL);
}

static void test_stream_timeout_safe_hint(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.no_level = true;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    run(&fm, RUN_STREAM, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "not available in safe mode (see digmo info)") != NULL);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_GET_INPUT_GAIN) == 1);
}

static void test_adjust_save_pending(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.save_fails = true;
    run(&fm, RUN_ADJUST, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "pending") != NULL && strstr(g_out, "52") != NULL);
}

static void test_adjust_interrupt(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.interrupt_at_ms = 500;
    run(&fm, RUN_ADJUST, TONE_MARK, 0);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "interrupted; the modem finishes the adjustment and saves on its own") !=
          NULL);
}

static void test_twist_value(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.twist_mark = (int16_t)(-20.5 * 256);
    fm.twist_space = (int16_t)(-26.0 * 256);
    run(&fm, RUN_TWIST, TONE_MARK, 0);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "mark -20.5 dB, space -26.0 dB -> set input-twist=6") != NULL);
    printf("--- twist ---\n%s", g_out);
}

static void test_twist_clamped(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.twist_mark = (int16_t)(-10 * 256);
    fm.twist_space = (int16_t)(-30 * 256);
    run(&fm, RUN_TWIST, TONE_MARK, 0);
    CHECK(strstr(g_out, "input-twist=9") != NULL);
}

static void test_twist_no_signal(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    run(&fm, RUN_TWIST, TONE_MARK, 0);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "no 1200 baud signal heard") != NULL);
}

static void test_tone_runs_and_stops(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    run(&fm, RUN_TONE, TONE_MARK, 2);
    CHECK(g_rc == 0);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_SEND_MARK) == 1);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STOP_TX) == 1);
    CHECK(last_sent(&fm)->port == 0 && last_sent(&fm)->data[0] == KISS_HW_STOP_TX);
    CHECK(fm.now >= 2000);
}

static void test_tone_interrupt_sends_stop(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.interrupt_at_ms = 500;
    run(&fm, RUN_TONE, TONE_BOTH, 60);
    CHECK(g_rc == 0);
    CHECK(last_sent(&fm)->data[0] == KISS_HW_STOP_TX);
    CHECK(fm.now < 5000);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STOP_TX) == 1);
}

static void test_tone_ignored(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.ignore_tones = true;
    run(&fm, RUN_TONE, TONE_MARK, 5);
    CHECK(g_rc == 3);
    CHECK(strstr(g_out, "tone ignored: frames are being sent") != NULL);
    CHECK(last_sent(&fm)->data[0] == KISS_HW_STOP_TX);
    CHECK(fm.now >= 1200 && fm.now < 2000);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STOP_TX) == 1);
}

static void test_tone_slow_stat(void)
{
    /* counter refreshed only on 1 s boundaries: a 100 ms re-read would report "ignored" */
    static fake_modem_t fm;
    fake_modem_init(&fm);
    fm.slow_tone_stat = true;
    run(&fm, RUN_TONE, TONE_MARK, 3);
    CHECK(g_rc == 0);
    CHECK(strstr(g_out, "tone ignored") == NULL);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STOP_TX) == 1);
    CHECK(fm.now >= 3000);
    /* --time 1: stop at 1000 ms, the check still runs after it */
    fake_modem_init(&fm);
    fm.slow_tone_stat = true;
    run(&fm, RUN_TONE, TONE_MARK, 1);
    CHECK(g_rc == 0);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STOP_TX) == 1);
    CHECK(fm.now >= 1200);
    /* really ignored with a slow counter: exit 3, one stop */
    fake_modem_init(&fm);
    fm.slow_tone_stat = true;
    fm.ignore_tones = true;
    run(&fm, RUN_TONE, TONE_MARK, 1);
    CHECK(g_rc == 3);
    CHECK(fake_modem_count_sent(&fm, KISS_CMD_SETHW, KISS_HW_STOP_TX) == 1);
}

static void test_tone_stop(void)
{
    static fake_modem_t fm;
    fake_modem_init(&fm);
    run(&fm, RUN_TONE, TONE_STOP, 0);
    CHECK(g_rc == 0);
    CHECK(fm.nsent == 1 && fm.sent[0].port == 0 && fm.sent[0].data[0] == KISS_HW_STOP_TX);
}

static int run_meter(fake_modem_t *fm, meter_action_t act, char *out_buf, size_t out_sz,
                     char *err_buf, size_t err_sz, bool *explained)
{
    link_t l;
    link_init(&l, &fm->t, NULL);
    cmd_ctx_t c = {1000, 10000, 20000, 8000, 0};
    FILE *fo = tmpfile();
    FILE *fe = tmpfile();
    int rc = cmd_meter(&l, &c, fo, fe, act);
    rewind(fo);
    size_t no = fread(out_buf, 1, out_sz - 1, fo);
    out_buf[no] = 0;
    fclose(fo);
    rewind(fe);
    size_t ne = fread(err_buf, 1, err_sz - 1, fe);
    err_buf[ne] = 0;
    fclose(fe);
    if (explained != NULL) {
        *explained = l.explained;
    }
    return rc;
}

static void test_meter_on_off_get(void)
{
    static fake_modem_t fm;
    char o[256], e[256];
    bool exp = false;
    fake_modem_init(&fm);

    CHECK(run_meter(&fm, METER_GET, o, sizeof o, e, sizeof e, &exp) == 0);
    CHECK(strcmp(o, "meter off\n") == 0 && e[0] == '\0');

    CHECK(run_meter(&fm, METER_ON, o, sizeof o, e, sizeof e, &exp) == 0);
    CHECK(strcmp(o, "meter on\n") == 0 && fm.meter_on);

    CHECK(run_meter(&fm, METER_GET, o, sizeof o, e, sizeof e, &exp) == 0);
    CHECK(strcmp(o, "meter on\n") == 0);

    CHECK(run_meter(&fm, METER_OFF, o, sizeof o, e, sizeof e, &exp) == 0);
    CHECK(strcmp(o, "meter off\n") == 0 && !fm.meter_on);
}

static void test_meter_busy_safe_unknown(void)
{
    static fake_modem_t fm;
    char o[256], e[256];
    bool exp = false;

    /* Busy -> exit 3, stderr diagnostic, explained = true. */
    fake_modem_init(&fm);
    fm.meter_busy = true;
    CHECK(run_meter(&fm, METER_ON, o, sizeof o, e, sizeof e, &exp) == DIGMO_EXIT_TIMEOUT);
    CHECK(exp && strstr(e, "digmo: modem is busy") != NULL);

    /* Safe mode -> timeout, safe-mode hint printed, explained = true. */
    fake_modem_init(&fm);
    fm.meter_silent = true;
    fm.stats[TNC_STAT_SAFE_MODE] = 1;
    CHECK(run_meter(&fm, METER_ON, o, sizeof o, e, sizeof e, &exp) == DIGMO_EXIT_TIMEOUT);
    CHECK(exp && strstr(o, "not available in safe mode (see digmo info)") != NULL);

    /* Unknown status -> exit 6, stderr diagnostic, explained = true. */
    fake_modem_init(&fm);
    fm.meter_reply_status = 9;
    CHECK(run_meter(&fm, METER_ON, o, sizeof o, e, sizeof e, &exp) == DIGMO_EXIT_FIRMWARE);
    CHECK(exp && strstr(e, "unknown meter status 9") != NULL);
}

int main(void)
{
    test_level_poll();
    test_stream_interrupt_sends_stop();
    test_stream_timeout_sends_stop();
    test_adjust_ok();
    test_adjust_unchanged();
    test_adjust_no_reply();
    test_adjust_timeout_safe_hint();
    test_twist_timeout_safe_hint();
    test_twist_timeout_normal();
    test_level_timeout_safe_hint();
    test_stream_timeout_safe_hint();
    test_adjust_save_pending();
    test_adjust_interrupt();
    test_twist_value();
    test_twist_clamped();
    test_twist_no_signal();
    test_tone_runs_and_stops();
    test_tone_interrupt_sends_stop();
    test_tone_ignored();
    test_tone_slow_stat();
    test_tone_stop();
    test_meter_on_off_get();
    test_meter_busy_safe_unknown();
    if (g_failures) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_cmd_audio: OK\n");
    return 0;
}
