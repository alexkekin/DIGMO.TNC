#include "cmd_monitor.h"

#include <string.h>

#include "ax25_fmt.h"
#include "digmo.h"

#define INDENT "             " /* 13 spaces: the width of "HH:MM:SS.mmm " */
#define INFO_WIDTH 78

/* Writes one frame block; returns true if the frame was decodable. */
static bool block(FILE *f, const char *ts, const link_frame_t *fr, const monitor_opts_t *o)
{
    char hdr[256];
    size_t off = 0;
    if (ax25_format_header(fr->data, fr->len, hdr, sizeof hdr, &off)) {
        fprintf(f, "%s [rx] %s\n", ts, hdr);
        if (off < fr->len)
            ax25_format_info(f, fr->data + off, fr->len - off, INDENT, INFO_WIDTH);
        if (o->hex)
            ax25_format_hex(f, fr->data, fr->len, INDENT);
        return true;
    }
    fprintf(f, "%s [rx] undecodable len=%zu\n", ts, fr->len);
    ax25_format_hex(f, fr->data, fr->len, INDENT);
    return false;
}

static void hw_line(FILE *f, const char *ts, const link_frame_t *fr)
{
    fprintf(f, "%s [hw]  ", ts);
    for (size_t i = 0; i < fr->len; i++)
        fprintf(f, " %02X", fr->data[i]);
    fputc('\n', f);
}

int cmd_monitor(link_t *l, FILE *out, const monitor_opts_t *o)
{
    unsigned long nframes = 0, bad = 0;
    bool log_failed = false;
    int rc = 0;
    FILE *dst[2] = {out, o->log};

    if (o->log) {
        char dt[20] = "";
        if (o->datetime)
            o->datetime(dt);
        fprintf(o->log, "=== digmo %s monitor %s port %s hw %s fw %s ===\n", DIGMO_VERSION, dt,
                o->port_name ? o->port_name : "", o->dev ? o->dev->hw : "",
                o->dev ? o->dev->fw : "");
        fflush(o->log);
    }
    for (;;) {
        link_frame_t fr;
        int st = link_next(l, &fr, 100);
        if (st == LINK_TIMEOUT)
            continue;
        if (st == LINK_INTR)
            break;
        if (st != LINK_OK) {
            rc = DIGMO_EXIT_PORT;
            break;
        }
        char ts[13] = "";
        if (o->timestamp)
            o->timestamp(ts);
        if (fr.cmd == 0 && fr.port == 0) {
            bool ok = true;
            for (int i = 0; i < 2; i++) {
                if (!dst[i])
                    continue;
                ok = block(dst[i], ts, &fr, o);
                fflush(dst[i]);
                if (i == 1 && ferror(dst[i]))
                    log_failed = true;
            }
            if (!ok)
                bad++;
            else
                nframes++;
        } else if (fr.cmd == 6 && o->all) {
            for (int i = 0; i < 2; i++) {
                if (dst[i]) {
                    hw_line(dst[i], ts, &fr);
                    fflush(dst[i]);
                    if (i == 1 && ferror(dst[i]))
                        log_failed = true;
                }
            }
        }
        if (log_failed) {
            fprintf(stderr, "digmo: cannot write the log file\n");
            rc = DIGMO_EXIT_FILE;
            break;
        }
    }
    for (int i = 0; i < 2; i++) {
        if (dst[i]) {
            fprintf(dst[i], "frames: %lu, undecodable %lu\n", nframes, bad);
            fflush(dst[i]);
        }
    }
    return rc;
}
