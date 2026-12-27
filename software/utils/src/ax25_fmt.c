#include "ax25_fmt.h"

#include <string.h>

#define MAX_ADDR 10
#define ADDR_LEN 7

static bool call_ok(const uint8_t *a, char *call, int *ssid)
{
    int n = 0;
    bool spaces = false;
    for (int i = 0; i < 6; i++) {
        uint8_t c = a[i] >> 1;
        if (a[i] & 1)
            return false;
        if (c == ' ') {
            spaces = true;
            continue;
        }
        if (spaces || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            return false;
        call[n++] = (char)c;
    }
    if (n == 0)
        return false;
    call[n] = '\0';
    *ssid = (a[6] >> 1) & 0x0F;
    return true;
}

/* Append s at pos (truncating); returns the would-be length. */
static size_t put(char *out, size_t max, size_t pos, const char *s)
{
    for (; *s; s++) {
        if (pos + 1 < max)
            out[pos] = *s;
        pos++;
    }
    return pos;
}

static size_t put_addr(char *out, size_t max, size_t pos, const char *call, int ssid)
{
    pos = put(out, max, pos, call);
    if (ssid) {
        char b[8];
        snprintf(b, sizeof b, "-%d", ssid);
        pos = put(out, max, pos, b);
    }
    return pos;
}

bool ax25_format_header(const uint8_t *f, size_t len, char *out, size_t max, size_t *info_off)
{
    if (max)
        out[0] = '\0';
    if (len < 15)
        return false;

    int naddr = 0;
    for (;;) {
        if ((size_t)(naddr + 1) * ADDR_LEN > len)
            return false;
        naddr++;
        if (f[naddr * ADDR_LEN - 1] & 1)
            break;
        if (naddr >= MAX_ADDR)
            return false;
    }
    if (naddr < 2)
        return false;
    size_t ci = (size_t)naddr * ADDR_LEN;
    if (ci >= len)
        return false;

    char call[MAX_ADDR][8];
    int ssid[MAX_ADDR];
    for (int i = 0; i < naddr; i++)
        if (!call_ok(f + i * ADDR_LEN, call[i], &ssid[i]))
            return false;

    bool dest_c = f[6] & 0x80, src_c = f[13] & 0x80;
    size_t p = 0;
    p = put_addr(out, max, p, call[1], ssid[1]);
    p = put(out, max, p, ">");
    p = put_addr(out, max, p, call[0], ssid[0]);
    for (int i = 2; i < naddr; i++) {
        p = put(out, max, p, ",");
        p = put_addr(out, max, p, call[i], ssid[i]);
        if (f[i * ADDR_LEN + 6] & 0x80)
            p = put(out, max, p, "*");
    }

    uint8_t ctl = f[ci];
    bool pf = ctl & 0x10;
    const char *pfs = (!dest_c && src_c) ? "F" : "P";
    char b[48];
    bool has_pid = false;
    p = put(out, max, p, " ");
    if (!(ctl & 1)) {
        snprintf(b, sizeof b, "I N(S)=%d N(R)=%d", (ctl >> 1) & 7, (ctl >> 5) & 7);
        p = put(out, max, p, b);
        has_pid = true;
    } else if ((ctl & 3) == 1) {
        static const char *const nm[4] = {"RR", "RNR", "REJ", "SREJ"};
        snprintf(b, sizeof b, "%s N(R)=%d", nm[(ctl >> 2) & 3], (ctl >> 5) & 7);
        p = put(out, max, p, b);
    } else {
        const char *name = NULL;
        switch (ctl & (uint8_t)~0x10) {
        case 0x03: name = "UI"; has_pid = true; break;
        case 0x2F: name = "SABM"; break;
        case 0x6F: name = "SABME"; break;
        case 0x43: name = "DISC"; break;
        case 0x0F: name = "DM"; break;
        case 0x63: name = "UA"; break;
        case 0x87: name = "FRMR"; break;
        case 0xAF: name = "XID"; break;
        case 0xE3: name = "TEST"; break;
        default: break;
        }
        if (name) {
            p = put(out, max, p, name);
        } else {
            snprintf(b, sizeof b, "U ctl=%02X", ctl);
            p = put(out, max, p, b);
        }
    }
    if (pf) {
        p = put(out, max, p, " ");
        p = put(out, max, p, pfs);
    }

    size_t off = ci + 1;
    if (has_pid && off < len) {
        snprintf(b, sizeof b, " pid=%02X", f[off]);
        p = put(out, max, p, b);
        off++;
    }
    snprintf(b, sizeof b, " len=%zu", len);
    p = put(out, max, p, b);

    if (p + 1 > max) {
        if (max)
            out[0] = '\0';
        return false;
    }
    out[p] = '\0';
    if (info_off)
        *info_off = off;
    return true;
}

void ax25_format_info(FILE *out, const uint8_t *info, size_t n, const char *indent, int width)
{
    int col = 0;
    bool open = false;
    for (size_t i = 0; i < n; i++) {
        char tok[8];
        int tl;
        if (info[i] >= 0x20 && info[i] <= 0x7E) {
            tok[0] = (char)info[i];
            tok[1] = '\0';
            tl = 1;
        } else {
            tl = snprintf(tok, sizeof tok, "<0x%02X>", info[i]);
        }
        if (open && col + tl > width) {
            fputc('\n', out);
            col = 0;
            open = false;
        }
        if (!open) {
            fputs(indent, out);
            open = true;
        }
        fputs(tok, out);
        col += tl;
    }
    if (open)
        fputc('\n', out);
}

void ax25_format_hex(FILE *out, const uint8_t *data, size_t n, const char *indent)
{
    for (size_t i = 0; i < n; i += 16) {
        fprintf(out, "%s%04zX ", indent, i);
        for (size_t j = i; j < i + 16 && j < n; j++)
            fprintf(out, " %02X", data[j]);
        fputc('\n', out);
    }
}
