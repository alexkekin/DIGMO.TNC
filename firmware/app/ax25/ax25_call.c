#include "ax25_call.h"

static bool is_alnum_upper(char ch)
{
    return (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9');
}

bool ax25_call_is_set(const ax25_call_t *c)
{
    return c->call[0] != '\0';
}

bool ax25_call_valid(const ax25_call_t *c)
{
    if (c->call[0] == '\0') {
        for (int i = 1; i < 6; i++) {
            if (c->call[i] != '\0') {
                return false;
            }
        }
        return c->ssid == 0;
    }
    if (c->ssid > 15 || !is_alnum_upper(c->call[0])) {
        return false;
    }
    bool pad = false;
    for (int i = 1; i < 6; i++) {
        if (c->call[i] == ' ') {
            pad = true;
        } else if (pad || !is_alnum_upper(c->call[i])) {
            return false;
        }
    }
    return true;
}

bool ax25_call_parse(const char *text, size_t len, ax25_call_t *out)
{
    ax25_call_t c = { { 0 }, 0 };
    if (len == 0) {
        *out = c;
        return true;
    }
    size_t n = 0;
    while (n < len && text[n] != '-') {
        char ch = text[n];
        if (ch >= 'a' && ch <= 'z') {
            ch = (char)(ch - 'a' + 'A');
        }
        if (n >= 6 || !is_alnum_upper(ch)) {
            return false;
        }
        c.call[n++] = ch;
    }
    if (n == 0) {
        return false;
    }
    for (size_t i = n; i < 6; i++) {
        c.call[i] = ' ';
    }
    if (n < len) {                      /* text[n] == '-' */
        size_t d = len - n - 1;         /* number of SSID digits */
        const char *s = text + n + 1;
        if (d < 1 || d > 2 || s[0] < '0' || s[0] > '9') {
            return false;
        }
        unsigned v = (unsigned)(s[0] - '0');
        if (d == 2) {
            if (s[0] == '0' || s[1] < '0' || s[1] > '9') {
                return false;
            }
            v = v * 10u + (unsigned)(s[1] - '0');
        }
        if (v > 15u) {
            return false;
        }
        c.ssid = (uint8_t)v;
    }
    *out = c;
    return true;
}

size_t ax25_call_format(const ax25_call_t *c, char *out, size_t max)
{
    size_t n = 0;
    if (ax25_call_is_set(c)) {
        char tmp[10];
        for (int i = 0; i < 6 && c->call[i] != ' ' && c->call[i] != '\0'; i++) {
            tmp[n++] = c->call[i];
        }
        if (c->ssid != 0) {
            tmp[n++] = '-';
            if (c->ssid >= 10) {
                tmp[n++] = '1';
            }
            tmp[n++] = (char)('0' + c->ssid % 10);
        }
        if (n > max) {
            n = max;
        }
        for (size_t i = 0; i < n; i++) {
            out[i] = tmp[i];
        }
    }
    if (n < max) {
        out[n] = '\0';
    }
    return n;
}

void ax25_call_to_addr(const ax25_call_t *c, uint8_t addr[7])
{
    for (int i = 0; i < 6; i++) {
        addr[i] = (uint8_t)((uint8_t)c->call[i] << 1);
    }
    addr[6] = (uint8_t)(0x60u | ((unsigned)(c->ssid & 0x0F) << 1));
}

bool ax25_call_match_addr(const ax25_call_t *c, const uint8_t addr[7])
{
    for (int i = 0; i < 6; i++) {
        if (addr[i] != (uint8_t)((uint8_t)c->call[i] << 1)) {
            return false;
        }
    }
    return ((addr[6] >> 1) & 0x0F) == (c->ssid & 0x0F);
}

bool ax25_call_is_alias(const ax25_call_t *c)
{
    static const char wide[4] = { 'W', 'I', 'D', 'E' };
    static const char trace[5] = { 'T', 'R', 'A', 'C', 'E' };
    static const char relay[5] = { 'R', 'E', 'L', 'A', 'Y' };
    const char *p = c->call;
    bool wide_d = true, trace_d = true, relay_ok = true;
    for (int i = 0; i < 4; i++) {
        wide_d = wide_d && p[i] == wide[i];
    }
    wide_d = wide_d && p[4] >= '0' && p[4] <= '9' && p[5] == ' ';
    for (int i = 0; i < 5; i++) {
        trace_d = trace_d && p[i] == trace[i];
        relay_ok = relay_ok && p[i] == relay[i];
    }
    trace_d = trace_d && (p[5] == ' ' || (p[5] >= '0' && p[5] <= '9'));
    relay_ok = relay_ok && p[5] == ' ';
    return wide_d || trace_d || relay_ok;
}
