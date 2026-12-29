/* PC unit tests for values. */
#include "values.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "test_util.h"

#define check_parse(arg, id_, raw_) check_parse_at(__LINE__, arg, id_, raw_)
#define check_reject(arg) check_reject_at(__LINE__, arg)
#define CHECK_FMT(id, raw, expect) check_fmt_at(__LINE__, id, raw, expect)

static void check_parse_at(int line, const char *arg, setting_id_t id, int raw)
{
    setting_t s = {SET_COUNT, 12345};
    char err[96] = "";
    if (!values_parse_setting(arg, &s, err, sizeof err) || s.id != id || s.raw != raw) {
        printf("%s:%d: parse '%s' failed (%s), got id %d raw %d\n", __FILE__, line, arg, err,
               (int)s.id, s.raw);
        g_failures++;
    }
}

static void check_reject_at(int line, const char *arg)
{
    setting_t s;
    char err[96] = "";
    if (values_parse_setting(arg, &s, err, sizeof err) || err[0] == '\0') {
        printf("%s:%d: '%s' should be rejected with a message\n", __FILE__, line, arg);
        g_failures++;
    }
}

static void check_fmt_at(int line, setting_id_t id, int raw, const char *expect)
{
    char buf[64];
    values_format(id, raw, buf, sizeof buf);
    if (strcmp(buf, expect) != 0) {
        printf("%s:%d: format got '%s', expected '%s'\n", __FILE__, line, buf, expect);
        g_failures++;
    }
}

int main(void)
{
    check_parse("modem=1200", SET_MODEM, 1);
    check_parse("modem=300", SET_MODEM, 2);
    check_parse("modem=9600", SET_MODEM, 3);
    check_parse("modem=m17", SET_MODEM, 4);
    check_parse("modem=M17", SET_MODEM, 4);
    check_parse("m17-can=0", SET_M17_CAN, 0);
    check_parse("m17-can=15", SET_M17_CAN, 15);
    check_parse("m17-tx-invert=on", SET_M17_TX_INVERT, 1);
    check_parse("m17-tx-invert=off", SET_M17_TX_INVERT, 0);
    check_parse("fx25=off", SET_FX25, 0);
    check_parse("fx25=16", SET_FX25, 1);
    check_parse("fx25=32", SET_FX25, 2);
    check_parse("fx25=64", SET_FX25, 3);
    check_parse("fx25=auto", SET_FX25, 4);
    check_parse("input-gain=3", SET_INPUT_GAIN, 3);
    check_parse("input-twist=-3", SET_INPUT_TWIST, -3);
    check_parse("output-gain=200", SET_OUTPUT_GAIN, 200);
    check_parse("output-twist=60", SET_OUTPUT_TWIST, 60);
    check_parse("passall=on", SET_PASSALL, 1);
    check_parse("txdelay=300ms", SET_TXDELAY, 30);
    check_parse("txdelay=300", SET_TXDELAY, 30); /* bare number = ms */
    check_parse("txdelay=45u", SET_TXDELAY, 45); /* units */
    check_parse("persist=63", SET_PERSIST, 63);
    check_parse("slottime=100ms", SET_SLOTTIME, 10);
    check_parse("txtail=0", SET_TXTAIL, 0);
    check_parse("duplex=full", SET_DUPLEX, 1);
    check_reject("modem=4800");
    check_reject("modem=1");
    check_reject("modem=0");
    check_reject("m17-can=16");
    check_reject("m17-can=-1");
    check_reject("m17-tx-invert=yes");
    check_reject("fx25=8");
    check_reject("fx25=on");
    check_reject("input-gain=5");
    check_reject("input-twist=10");
    check_reject("output-gain=256");
    check_reject("output-twist=101");
    check_reject("txdelay=305ms");
    check_reject("txdelay=2560ms");
    check_reject("txdelay.0=300"); /* port suffixes removed */
    check_reject("txdelay.1=300");
    check_reject("input-gain.0=2");
    check_reject("txdelay.2=100");
    check_reject("bogus=1");
    check_reject("input-gain");

    CHECK_FMT(SET_MODEM, 1, "1200 (AFSK 1200)");
    CHECK_FMT(SET_MODEM, 2, "300 (AFSK 300)");
    CHECK_FMT(SET_MODEM, 3, "9600 (FSK 9600 G3RUH)");
    CHECK_FMT(SET_MODEM, 4, "m17 (M17 Packet)");
    CHECK_FMT(SET_M17_CAN, 7, "7");
    CHECK_FMT(SET_M17_TX_INVERT, 0, "off");
    CHECK_FMT(SET_M17_TX_INVERT, 1, "on");
    CHECK_FMT(SET_FX25, 0, "off");
    CHECK_FMT(SET_FX25, 1, "16");
    CHECK_FMT(SET_FX25, 2, "32");
    CHECK_FMT(SET_FX25, 3, "64");
    CHECK_FMT(SET_FX25, 4, "auto");
    CHECK_FMT(SET_INPUT_GAIN, 3, "3 (x-15)");
    CHECK_FMT(SET_INPUT_TWIST, 5, "+5 dB");
    CHECK_FMT(SET_OUTPUT_GAIN, 200, "200 (-5.5 dB)");
    CHECK_FMT(SET_OUTPUT_TWIST, 60, "60 (mark 80 %, space 100 %)");
    CHECK_FMT(SET_PERSIST, 63, "63 (25.0 %)");
    CHECK_FMT(SET_TXDELAY, 50, "500 ms");
    CHECK_FMT(SET_DUPLEX, 0, "half");
    CHECK_FMT(SET_PASSALL, 0, "off");

    CHECK(values_is_kiss_param(SET_TXDELAY) && values_is_kiss_param(SET_DUPLEX));
    CHECK(!values_is_kiss_param(SET_PASSALL));
    CHECK(!values_is_kiss_param(SET_MODEM));
    CHECK(strcmp(values_name(SET_INPUT_GAIN), "input-gain") == 0);
    CHECK(strcmp(values_name(SET_MODEM), "modem") == 0);

    CHECK(fabs(values_level_pct(32760) - 50.0) < 0.01);
    CHECK(fabs(values_level_dbfs(32760) + 6.02) < 0.01);
    CHECK(isinf(values_level_dbfs(0)) && values_level_dbfs(0) < 0);
    CHECK(values_twist_db((int16_t)0xEB80) == -20.5);

    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    printf("test_values: all passed\n");
    return 0;
}
