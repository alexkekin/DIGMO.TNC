/* PC unit tests for app/ax25/digi (WIDE1-1 fill-in digipeater core). */
#include "ax25_call.h"
#include "digi.h"
#include "test_util.h"

#include <string.h>

#define MAXF 400

/* "CALL-n" or "CALL-n*" (H set) -> 7-byte address. */
static void put_addr(uint8_t *p, const char *text, bool last)
{
    size_t n = strlen(text);
    bool h = n > 0 && text[n - 1] == '*';
    ax25_call_t c;
    bool ok = ax25_call_parse(text, h ? n - 1 : n, &c);
    CHECK(ok);
    ax25_call_to_addr(&c, p);
    if (h) {
        p[6] |= 0x80u;
    }
    if (last) {
        p[6] |= 0x01u;
    }
}

/* path: comma separated digipeaters, "" for none. Returns the frame length. */
static size_t build(uint8_t *f, const char *dest, const char *src, const char *path,
                    uint8_t control, uint8_t pid, const char *info)
{
    char buf[128];
    const char *hops[10];
    size_t nh = 0;
    strncpy(buf, path, sizeof buf - 1);
    buf[sizeof buf - 1] = '\0';
    for (char *t = strtok(buf, ","); t != NULL && nh < 10; t = strtok(NULL, ",")) {
        hops[nh++] = t;
    }
    size_t len = 0;
    put_addr(f + len, dest, false);
    len += 7;
    put_addr(f + len, src, nh == 0);
    len += 7;
    for (size_t i = 0; i < nh; i++) {
        put_addr(f + len, hops[i], i + 1 == nh);
        len += 7;
    }
    f[len++] = control;
    f[len++] = pid;
    size_t il = strlen(info);
    memcpy(f + len, info, il);
    return len + il;
}

static size_t ui(uint8_t *f, const char *src, const char *path, const char *info)
{
    return build(f, "APRS", src, path, 0x03, 0xF0, info);
}

static digi_t g_d;

static void setup(void)
{
    ax25_call_t me;
    bool ok = ax25_call_parse("N0CALL-1", 8, &me);
    CHECK(ok);
    digi_init(&g_d, &me);
}

static bool run(const uint8_t *f, size_t len, uint32_t now, uint8_t *out, size_t *out_len)
{
    return digi_process(&g_d, f, len, now, out, MAXF, out_len);
}

static void check_stats(uint32_t rep, uint32_t dup, uint32_t ign)
{
    CHECK_EQ_INT(g_d.stats.repeated, rep);
    CHECK_EQ_INT(g_d.stats.dupes, dup);
    CHECK_EQ_INT(g_d.stats.ignored, ign);
}

static void test_wide1_replaced(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF], exp[MAXF];
    size_t len = ui(f, "N1ABC-7", "WIDE1-1,WIDE2-1", ">hello");
    size_t el = ui(exp, "N1ABC-7", "N0CALL-1*,WIDE2-1", ">hello");
    size_t ol = 0;
    CHECK(run(f, len, 1000, out, &ol));
    CHECK_EQ_INT(ol, el);
    CHECK(memcmp(out, exp, el) == 0);
    CHECK_EQ_INT(out[20], 0xE2);          /* not last: extension bit clear */
    check_stats(1, 0, 0);

    /* WIDE1-1 as the last address keeps the extension bit */
    len = ui(f, "N1ABC-7", "WIDE1-1", ">x");
    CHECK(run(f, len, 1000, out, &ol));
    CHECK_EQ_INT(ol, len);
    CHECK_EQ_INT(out[20], 0xE3);
    ax25_call_t me;
    bool ok = ax25_call_parse("N0CALL-1", 8, &me);
    CHECK(ok);
    CHECK(ax25_call_match_addr(&me, &out[14]));
    check_stats(2, 0, 0);
}

static void test_mycall_in_path(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF], exp[MAXF];
    size_t len = ui(f, "N1ABC", "N0CALL-1,WIDE2-2", ">a");
    size_t el = ui(exp, "N1ABC", "N0CALL-1*,WIDE2-2", ">a");
    size_t ol = 0;
    CHECK(run(f, len, 0, out, &ol));
    CHECK_EQ_INT(ol, el);
    CHECK(memcmp(out, exp, el) == 0);
    check_stats(1, 0, 0);
}

static void test_not_repeated(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0, len;
    uint32_t ign = 0;

    len = ui(f, "N1ABC", "WIDE2-1", ">a");
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = ui(f, "N1ABC", "WIDE1-1*,WIDE2-1", ">b");
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = ui(f, "N1ABC", "WIDE2-2,WIDE1-1", ">c");
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = ui(f, "N1ABC", "", ">d");                    /* no path */
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = ui(f, "N1ABC", "WIDE1-2", ">e");             /* other SSID */
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = ui(f, "N0CALL-1", "WIDE1-1", ">f");          /* our own frame */
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = build(f, "APRS", "N1ABC", "WIDE1-1", 0x13, 0xF0, ">g");
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    len = build(f, "APRS", "N1ABC", "WIDE1-1", 0x03, 0xCF, ">h");
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, ++ign);

    /* same call, other SSID: repeated */
    len = ui(f, "N0CALL-9", "WIDE1-1", ">i");
    CHECK(run(f, len, 0, out, &ol));
    check_stats(1, 0, ign);
}

static void test_dupe_window(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0;
    size_t len = ui(f, "N1ABC", "WIDE1-1", ">dup");
    CHECK(run(f, len, 5000, out, &ol));
    check_stats(1, 0, 0);
    CHECK(!run(f, len, 5000 + 29999, out, &ol));
    check_stats(1, 1, 0);
    CHECK(run(f, len, 5000 + 30000, out, &ol));
    check_stats(2, 1, 0);
}

static void test_dupe_other_path(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0;
    size_t len = ui(f, "N1ABC", "WIDE1-1", ">same");
    CHECK(run(f, len, 0, out, &ol));
    len = ui(f, "N1ABC", "WIDE1-1,WIDE2-2", ">same");
    CHECK(!run(f, len, 100, out, &ol));
    check_stats(1, 1, 0);
    /* other payload with that path is new */
    len = ui(f, "N1ABC", "WIDE1-1,WIDE2-2", ">other");
    CHECK(run(f, len, 200, out, &ol));
    check_stats(2, 1, 0);
    /* other source SSID is a different frame */
    len = ui(f, "N1ABC-2", "WIDE1-1", ">same");
    CHECK(run(f, len, 300, out, &ol));
    check_stats(3, 1, 0);
}

static void test_own_output_fed_back(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF], back[MAXF];
    size_t ol = 0, bl = 0;
    size_t len = ui(f, "N1ABC", "WIDE1-1,WIDE1-1", ">loop");
    CHECK(run(f, len, 0, out, &ol));
    /* out: N0CALL-1*,WIDE1-1 -- its next unused hop is WIDE1-1 again */
    CHECK(!digi_process(&g_d, out, ol, 10000, back, MAXF, &bl));
    check_stats(1, 1, 0);
    /* single-hop output: no unused hop left, so ignored before the dupe check */
    len = ui(f, "N1ABC", "WIDE1-1", ">single");
    CHECK(run(f, len, 0, out, &ol));
    CHECK(!digi_process(&g_d, out, ol, 10000, back, MAXF, &bl));
    check_stats(2, 1, 1);
}

static void test_eviction(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0, len;
    char info[16];
    for (unsigned i = 0; i < DIGI_DUPE_SLOTS + 1; i++) {
        snprintf(info, sizeof info, ">n%u", i);
        len = ui(f, "N1ABC", "WIDE1-1", info);
        CHECK(run(f, len, 1000 + i, out, &ol));
    }
    check_stats(DIGI_DUPE_SLOTS + 1, 0, 0);
    /* the first was evicted (oldest) */
    len = ui(f, "N1ABC", "WIDE1-1", ">n0");
    CHECK(run(f, len, 2000, out, &ol));
    /* the last is still there */
    snprintf(info, sizeof info, ">n%u", DIGI_DUPE_SLOTS);
    len = ui(f, "N1ABC", "WIDE1-1", info);
    CHECK(!run(f, len, 2001, out, &ol));
    check_stats(DIGI_DUPE_SLOTS + 2, 1, 0);
}

static void test_time_wrap(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0;
    size_t len = ui(f, "N1ABC", "WIDE1-1", ">wrap");
    CHECK(run(f, len, 0xFFFFF000u, out, &ol));
    CHECK(!run(f, len, 0x00001000u, out, &ol));
    check_stats(1, 1, 0);
}

static void test_long_path(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0;
    size_t len = ui(f, "N1ABC", "D1*,D2*,D3*,D4*,D5*,D6*,D7*,WIDE1-1", ">long");
    CHECK_EQ_INT(len, 10 * 7 + 2 + 5);
    CHECK(run(f, len, 0, out, &ol));
    CHECK_EQ_INT(ol, len);
    CHECK_EQ_INT(out[9 * 7 + 6], 0xE3);
    check_stats(1, 0, 0);
}

static void test_malformed(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0;
    size_t len = ui(f, "N1ABC", "WIDE1-1", "");
    CHECK_EQ_INT(len, 23);
    /* cut after the addresses: no control/PID */
    CHECK(!run(f, 21, 0, out, &ol));
    check_stats(0, 0, 1);
    /* control but no PID */
    CHECK(!run(f, 22, 0, out, &ol));
    check_stats(0, 0, 2);
    /* cut inside an address */
    CHECK(!run(f, 17, 0, out, &ol));
    check_stats(0, 0, 3);
    /* empty */
    CHECK(!run(f, 0, 0, out, &ol));
    check_stats(0, 0, 4);
    /* only a destination address with the end bit */
    uint8_t one[9];
    memcpy(one, f, 7);
    one[6] |= 0x01u;
    one[7] = 0x03;
    one[8] = 0xF0;
    CHECK(!run(one, sizeof one, 0, out, &ol));
    check_stats(0, 0, 5);
    /* 11 addresses, no end bit within 10 */
    len = ui(f, "N1ABC", "WIDE1-1,D2,D3,D4,D5,D6,D7,D8,D9", ">x");
    CHECK_EQ_INT(len, 11 * 7 + 2 + 2);
    CHECK(!run(f, len, 0, out, &ol));
    check_stats(0, 0, 6);
}

static void test_out_too_small(void)
{
    setup();
    uint8_t f[MAXF], out[MAXF];
    size_t ol = 0;
    size_t len = ui(f, "N1ABC", "WIDE1-1", ">small");
    CHECK(!digi_process(&g_d, f, len, 0, out, len - 1, &ol));
    check_stats(0, 0, 1);
    /* not recorded as seen: the same frame with room is repeated */
    CHECK(digi_process(&g_d, f, len, 1, out, len, &ol));
    CHECK_EQ_INT(ol, len);
    check_stats(1, 0, 1);
}

int main(void)
{
    test_wide1_replaced();
    test_mycall_in_path();
    test_not_repeated();
    test_dupe_window();
    test_dupe_other_path();
    test_own_output_fed_back();
    test_eviction();
    test_time_wrap();
    test_long_path();
    test_malformed();
    test_out_too_small();
    return test_summary("test_digi");
}
