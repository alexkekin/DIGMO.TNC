/* PC unit tests for app/ax25/ax25_call. */
#include "ax25_call.h"
#include "test_util.h"

#include <string.h>

static bool parse(const char *s, ax25_call_t *c)
{
    return ax25_call_parse(s, strlen(s), c);
}

static void test_parse_ok(void)
{
    ax25_call_t c;
    CHECK(parse("N0CALL-1", &c));
    CHECK(memcmp(c.call, "N0CALL", 6) == 0);
    CHECK_EQ_INT(c.ssid, 1);
    CHECK(parse("n0call", &c));
    CHECK(memcmp(c.call, "N0CALL", 6) == 0);
    CHECK_EQ_INT(c.ssid, 0);
    CHECK(parse("AB1", &c));
    CHECK(memcmp(c.call, "AB1   ", 6) == 0);
    CHECK(parse("N0CALL-15", &c));
    CHECK_EQ_INT(c.ssid, 15);
    CHECK(parse("N0CALL-0", &c));
    CHECK_EQ_INT(c.ssid, 0);
    CHECK(parse("", &c));
    CHECK(!ax25_call_is_set(&c));
    CHECK(ax25_call_valid(&c));
}

static void test_parse_reject(void)
{
    static const char *const bad[] = { "N0CALL-16", "N0CALL-", "N0CALLX", "-1", " N0CALL",
                                       "N0 CAL", "N0CALL-01", "N0CALL-1x", "N0CALL-100" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        ax25_call_t c;
        CHECK(!parse(bad[i], &c));
    }
}

static void test_format(void)
{
    ax25_call_t c;
    char buf[16];
    CHECK(parse("N0CALL", &c));
    CHECK_EQ_INT(ax25_call_format(&c, buf, sizeof buf), 6);
    CHECK(strcmp(buf, "N0CALL") == 0);
    CHECK(parse("ab1-15", &c));
    CHECK_EQ_INT(ax25_call_format(&c, buf, sizeof buf), 6);
    CHECK(strcmp(buf, "AB1-15") == 0);
    CHECK(parse("N0CALL-7", &c));
    CHECK_EQ_INT(ax25_call_format(&c, buf, sizeof buf), 8);
    CHECK(strcmp(buf, "N0CALL-7") == 0);
    ax25_call_t none;
    memset(&none, 0, sizeof none);
    buf[0] = 'x';
    CHECK_EQ_INT(ax25_call_format(&none, buf, sizeof buf), 0);
    CHECK_EQ_INT(buf[0], 0);
    CHECK_EQ_INT(ax25_call_format(&c, buf, 3), 3);   /* truncated, no NUL room */
}

static void test_addr(void)
{
    ax25_call_t c;
    uint8_t a[7];
    static const uint8_t wide[7] = { 0xAE, 0x92, 0x88, 0x8A, 0x62, 0x40, 0x62 };
    CHECK(parse("WIDE1-1", &c));
    ax25_call_to_addr(&c, a);
    CHECK(memcmp(a, wide, 7) == 0);
    a[6] |= 0x81;   /* H and extension bits */
    CHECK(ax25_call_match_addr(&c, a));
    a[6] = (uint8_t)((a[6] & 0xE1) | (2 << 1));
    CHECK(!ax25_call_match_addr(&c, a));
    ax25_call_to_addr(&c, a);
    a[2] ^= 0x02;
    CHECK(!ax25_call_match_addr(&c, a));
}

static void test_valid(void)
{
    ax25_call_t c = { { 'N', '0', '\0', 'A', 'L', 'L' }, 1 };
    CHECK(!ax25_call_valid(&c));
    ax25_call_t d = { { 'N', '0', 'C', 'A', 'L', 'L' }, 16 };
    CHECK(!ax25_call_valid(&d));
    d.ssid = 15;
    CHECK(ax25_call_valid(&d));
    ax25_call_t e = { { 'A', ' ', 'B', ' ', ' ', ' ' }, 0 };
    CHECK(!ax25_call_valid(&e));
}

static void test_alias(void)
{
    static const char *const alias[] = { "WIDE1-1", "wide2", "WIDE7-7", "WIDE3-2", "TRACE", "TRACE3-3", "RELAY", "RELAY-1", "WIDE9" };
    static const char *const ok[] = { "WIDE", "WIDEX", "WIDE12", "TRACEX", "RELA", "RELAYS", "N0CALL-1", "W1DE1", "TRACEA" };
    for (size_t i = 0; i < sizeof alias / sizeof alias[0]; i++) {
        ax25_call_t c;
        CHECK(ax25_call_parse(alias[i], strlen(alias[i]), &c));
        CHECK(ax25_call_is_alias(&c));
    }
    for (size_t i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        ax25_call_t c;
        CHECK(ax25_call_parse(ok[i], strlen(ok[i]), &c));
        CHECK(!ax25_call_is_alias(&c));
    }
    ax25_call_t none = { { 0 }, 0 };
    CHECK(!ax25_call_is_alias(&none));
}

int main(void)
{
    test_alias();
    test_parse_ok();
    test_parse_reject();
    test_format();
    test_addr();
    test_valid();
    return test_summary("test_ax25_call");
}
