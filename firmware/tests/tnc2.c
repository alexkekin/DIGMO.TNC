/* AX.25 frame -> TNC2 text (PC tools and tests only). */
#include "tnc2.h"

#include <stdio.h>

#define ADDR_LEN 7u
#define MAX_ADDR 10u /* dest + src + 8 digipeaters */

typedef struct {
    char *out;
    size_t cap;
    size_t n;
} sink_t;

static void put_char(sink_t *s, char c)
{
    if (s->n + 1u < s->cap) {
        s->out[s->n] = c;
    }
    s->n++;
}

static void put_str(sink_t *s, const char *str)
{
    while (*str != '\0') {
        put_char(s, *str++);
    }
}

/* Callsign + optional -SSID; returns 0 or -1 if a callsign character is not printable. */
static int put_addr(sink_t *s, const uint8_t *a)
{
    size_t last = 0;
    char call[6];
    for (size_t i = 0; i < 6; i++) {
        char c = (char)(a[i] >> 1);
        if (c < 0x20 || c > 0x7E) {
            return -1;
        }
        call[i] = c;
        if (c != ' ') {
            last = i + 1u;
        }
    }
    if (last == 0) {
        return -1;
    }
    for (size_t i = 0; i < last; i++) {
        put_char(s, call[i]);
    }
    unsigned ssid = (a[6] >> 1) & 0x0Fu;
    if (ssid != 0) {
        char t[8];
        snprintf(t, sizeof t, "-%u", ssid);
        put_str(s, t);
    }
    return 0;
}

int tnc2_format(const uint8_t *frame, size_t len, char *out, size_t cap)
{
    if (cap == 0) {
        return -1;
    }
    /* address field: 7-byte entries up to the one with the extension bit set */
    size_t naddr = 0;
    for (;;) {
        if ((naddr + 1u) * ADDR_LEN > len || naddr >= MAX_ADDR) {
            return -1;
        }
        naddr++;
        if (frame[naddr * ADDR_LEN - 1u] & 0x01u) {
            break;
        }
    }
    if (naddr < 2) {
        return -1;
    }

    sink_t s = { out, cap, 0 };
    if (put_addr(&s, frame + ADDR_LEN) < 0) { /* source */
        return -1;
    }
    put_char(&s, '>');
    if (put_addr(&s, frame) < 0) { /* destination */
        return -1;
    }
    for (size_t i = 2; i < naddr; i++) {
        put_char(&s, ',');
        if (put_addr(&s, frame + i * ADDR_LEN) < 0) {
            return -1;
        }
        if (frame[i * ADDR_LEN + 6] & 0x80u) {
            put_char(&s, '*');
        }
    }
    put_char(&s, ':');

    size_t pos = naddr * ADDR_LEN;
    pos += (len - pos >= 2u) ? 2u : (len - pos); /* skip control + PID */
    for (; pos < len; pos++) {
        uint8_t c = frame[pos];
        if (c >= 0x20 && c <= 0x7E) {
            put_char(&s, (char)c);
        } else {
            char t[8];
            snprintf(t, sizeof t, "<0x%02X>", c);
            put_str(&s, t);
        }
    }
    out[s.n < cap ? s.n : cap - 1u] = '\0';
    return (int)(s.n < cap ? s.n : cap - 1u);
}
