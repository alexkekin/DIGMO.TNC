/* PC unit tests for ax25_fmt. */
#include "ax25_fmt.h"

#include <stdio.h>
#include <string.h>

#include "test_util.h"

/* 7-byte address; `h` is the H bit (digipeater) or C bit (dest/source). */
static void mk_addr(uint8_t *o, const char *call, int ssid, int h, int last)
{
    size_t n = strlen(call);
    for (size_t i = 0; i < 6; i++)
        o[i] = (uint8_t)((i < n ? call[i] : ' ') << 1);
    o[6] = (uint8_t)(0x60 | (ssid << 1) | (h ? 0x80 : 0) | (last ? 1 : 0));
}

/* dest, src, no digis, control, then optional pid. Returns length. */
static size_t mk_simple(uint8_t *f, int dest_c, int src_c, uint8_t ctl, int pid)
{
    mk_addr(f, "APDR16", 0, dest_c, 0);
    mk_addr(f + 7, "R3ABC", 9, src_c, 1);
    size_t n = 14;
    f[n++] = ctl;
    if (pid >= 0)
        f[n++] = (uint8_t)pid;
    return n;
}

static void test_fmt_ui(void)
{
    uint8_t f[128];
    mk_addr(f, "APDR16", 0, 1, 0);
    mk_addr(f + 7, "R3ABC", 9, 0, 0);
    mk_addr(f + 14, "WIDE1", 1, 1, 0);
    mk_addr(f + 21, "WIDE2", 1, 0, 1);
    f[28] = 0x03;
    f[29] = 0xF0;
    const char *info = "!5545.12N/03737.45E>test";
    memcpy(f + 30, info, strlen(info));
    size_t len = 30 + strlen(info);
    char out[200], exp[200];
    size_t off = 0;
    CHECK(ax25_format_header(f, len, out, sizeof out, &off));
    snprintf(exp, sizeof exp, "R3ABC-9>APDR16,WIDE1-1*,WIDE2-1 UI pid=F0 len=%zu", len);
    CHECK(strcmp(out, exp) == 0);
    CHECK(off == 30);
    /* no info */
    CHECK(ax25_format_header(f, 30, out, sizeof out, &off) && off == 30);
}

static void test_fmt_i(void)
{
    uint8_t f[32];
    size_t len = mk_simple(f, 1, 0, 0x54, 0xF0);
    char out[100], exp[100];
    size_t off;
    CHECK(ax25_format_header(f, len, out, sizeof out, &off));
    snprintf(exp, sizeof exp, "R3ABC-9>APDR16 I N(S)=2 N(R)=2 P pid=F0 len=%zu", len);
    CHECK(strcmp(out, exp) == 0);
    CHECK(off == 16);
}

static void hdr(const uint8_t *f, size_t len, const char *exp_tail)
{
    char out[100], exp[100];
    size_t off;
    CHECK(ax25_format_header(f, len, out, sizeof out, &off));
    snprintf(exp, sizeof exp, "R3ABC-9>APDR16 %s len=%zu", exp_tail, len);
    if (strcmp(out, exp) != 0)
        printf("got '%s' expected '%s'\n", out, exp);
    CHECK(strcmp(out, exp) == 0);
}

static void test_fmt_s_u(void)
{
    uint8_t f[32];
    size_t len = mk_simple(f, 0, 1, (uint8_t)(0x01 | (5 << 5) | 0x10), -1);
    hdr(f, len, "RR N(R)=5 F");
    len = mk_simple(f, 1, 0, 0x3F, -1);
    hdr(f, len, "SABM P");
    len = mk_simple(f, 0, 1, 0x73, -1);
    hdr(f, len, "UA F");
    len = mk_simple(f, 1, 0, 0xCB, -1);
    hdr(f, len, "U ctl=CB");
    len = mk_simple(f, 0, 0, (uint8_t)(0x05 | (3 << 5)), -1);
    hdr(f, len, "RNR N(R)=3");
}

static void test_fmt_undecodable(void)
{
    uint8_t f[128];
    char out[100] = "x";
    size_t off;
    size_t len = mk_simple(f, 1, 0, 0x03, 0xF0);
    CHECK(ax25_format_header(f, len, out, sizeof out, &off));
    CHECK(!ax25_format_header(f, 10, out, sizeof out, &off));
    CHECK(out[0] == '\0');
    f[0] = (uint8_t)('a' << 1);
    CHECK(!ax25_format_header(f, len, out, sizeof out, &off));
    /* 11 addresses */
    for (int i = 0; i < 11; i++)
        mk_addr(f + i * 7, "AB1CD", 0, 0, i == 10);
    f[77] = 0x03;
    f[78] = 0xF0;
    CHECK(!ax25_format_header(f, 79, out, sizeof out, &off));
    /* no control byte after addresses */
    mk_addr(f, "APDR16", 0, 1, 0);
    mk_addr(f + 7, "R3ABC", 0, 0, 0);
    mk_addr(f + 14, "WIDE1", 0, 0, 1);
    CHECK(!ax25_format_header(f, 21, out, sizeof out, &off));
}

static void test_fmt_info_escape(void)
{
    const uint8_t info[] = {'h', 'i', 0x00, 0xFF, '\n'};
    char buf[128] = {0};
    FILE *t = tmpfile();
    CHECK(t != NULL);
    ax25_format_info(t, info, sizeof info, "", 78);
    rewind(t);
    CHECK(fgets(buf, sizeof buf, t) != NULL);
    CHECK(strcmp(buf, "hi<0x00><0xFF><0x0A>\n") == 0);
    fclose(t);
}

static void test_fmt_max_frame(void)
{
    uint8_t f[338];
    mk_addr(f, "APDR16", 0, 1, 0);
    mk_addr(f + 7, "R3ABC", 9, 0, 0);
    for (int i = 0; i < 8; i++)
        mk_addr(f + 14 + i * 7, "WIDE1", i + 1, i < 3, i == 7);
    size_t ci = 70;
    f[ci] = 0x03;
    f[ci + 1] = 0xF0;
    size_t off0 = ci + 2;
    for (size_t i = off0; i < sizeof f; i++)
        f[i] = (uint8_t)((i - off0) & 0xFF);
    char out[300];
    size_t off = 0;
    CHECK(ax25_format_header(f, sizeof f, out, sizeof out, &off));
    CHECK(off == off0);
    const char *indent = "    ";
    FILE *t = tmpfile();
    CHECK(t != NULL);
    ax25_format_info(t, f + off, sizeof f - off, indent, 78);
    rewind(t);
    char line[400];
    int lines = 0;
    while (fgets(line, sizeof line, t)) {
        size_t l = strlen(line);
        CHECK(l > 0 && line[l - 1] == '\n');
        l--;
        line[l] = '\0';
        CHECK(l <= strlen(indent) + 78);
        CHECK(strncmp(line, indent, strlen(indent)) == 0);
        /* the last '<' must have its closing '>' */
        const char *lt = strrchr(line, '<');
        CHECK(!lt || strchr(lt, '>') != NULL);
        lines++;
    }
    CHECK(lines > 1);
    fclose(t);
}

static void test_fmt_hex(void)
{
    uint8_t d[20];
    for (int i = 0; i < 20; i++)
        d[i] = (uint8_t)(0xC0 + i);
    FILE *t = tmpfile();
    CHECK(t != NULL);
    ax25_format_hex(t, d, sizeof d, "  ");
    rewind(t);
    char l1[200] = {0}, l2[200] = {0};
    CHECK(fgets(l1, sizeof l1, t) && fgets(l2, sizeof l2, t));
    CHECK(strncmp(l1, "  0000  C0 C1 ", 14) == 0);
    CHECK(strcmp(l2, "  0010  D0 D1 D2 D3\n") == 0);
    CHECK(fgetc(t) == EOF);
    fclose(t);
}

int main(void)
{
    test_fmt_ui();
    test_fmt_i();
    test_fmt_s_u();
    test_fmt_undecodable();
    test_fmt_info_escape();
    test_fmt_max_frame();
    test_fmt_hex();
    if (g_failures) {
        printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    printf("test_ax25_fmt: all passed\n");
    return 0;
}
