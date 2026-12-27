#include "cmd_stats.h"

#include <string.h>

#include "device.h"
#include "digmo.h"
#include "interrupt.h"
#include "kiss_hw.h"
#include "stat_names.h"

#define STATS_PER_FRAME 40u
#define STATS_MAX       256u

int stats_fetch(link_t *l, const cmd_ctx_t *c, stat_rec_t *out, size_t max, size_t *n)
{
    const uint8_t req[] = {KISS_HW_STATS, 0x01};
    link_frame_t f;
    size_t count = 0;
    bool got_frame = false;

    *n = 0;
    int st = link_send_hw(l, 0, req, sizeof req);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    for (;;) {
        st = link_wait_hw(l, 0, KISS_HW_STATS, 0x01, &f, c->timeout_ms);
        if (st == LINK_TIMEOUT && got_frame) {
            break;
        }
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        got_frame = true;
        size_t recs = f.len >= 2 ? (f.len - 2) / 5 : 0;
        for (size_t i = 0; i < recs && count < max; i++) {
            const uint8_t *p = f.data + 2 + i * 5;
            out[count].id = p[0];
            out[count].value = ((uint32_t)p[1] << 24) | ((uint32_t)p[2] << 16) |
                               ((uint32_t)p[3] << 8) | p[4];
            count++;
        }
        if (recs < STATS_PER_FRAME) {
            break;
        }
    }
    *n = count;
    return DIGMO_EXIT_OK;
}

static const stat_rec_t *find(const stat_rec_t *v, size_t n, uint8_t id)
{
    for (size_t i = 0; i < n; i++) {
        if (v[i].id == id) {
            return &v[i];
        }
    }
    return NULL;
}

void stats_render(FILE *out, const stat_rec_t *cur, size_t n, const stat_rec_t *prev,
                  size_t nprev, bool raw)
{
    for (size_t i = 0; i < n; i++) {
        const stat_info_t *si = stat_info(cur[i].id);
        char idname[16];
        const char *name;
        if (si) {
            name = si->name;
        } else {
            snprintf(idname, sizeof idname, "id_%u", (unsigned)cur[i].id);
            name = idname;
        }
        uint32_t v = cur[i].value;
        if (raw) {
            fprintf(out, "%u %s %lu\n", (unsigned)cur[i].id, name, (unsigned long)v);
            continue;
        }
        fprintf(out, "%-24s %10lu", name, (unsigned long)v);
        if (strcmp(name, "uptime_s") == 0) {
            fprintf(out, "  %lu:%02lu:%02lu", (unsigned long)(v / 3600),
                    (unsigned long)(v / 60 % 60), (unsigned long)(v % 60));
        } else if (strncmp(name, "load_cycles_", 12) == 0) {
            fprintf(out, "  (%.1f %% CPU)", v / 1680.0);
        } else if (strcmp(name, "peak") == 0) {
            fprintf(out, "  (%.1f %% FS)", v / 327.68);
        }
        if (nprev > 0 && si && si->kind == STAT_COUNTER) {
            const stat_rec_t *p = find(prev, nprev, cur[i].id);
            if (p) {
                fprintf(out, "  +%lu", (unsigned long)(uint32_t)(v - p->value));
            }
        }
        fputc('\n', out);
    }
}

static int check_format(link_t *l, const cmd_ctx_t *c)
{
    const uint8_t req[] = {KISS_HW_STATS, 0x00};
    link_frame_t f;
    int st = link_request(l, 0, req, sizeof req, KISS_HW_STATS, 0x00, &f, c->timeout_ms);
    if (st != LINK_OK) {
        return link_status_to_exit(st);
    }
    return f.len >= 3 && f.data[2] == 1 ? DIGMO_EXIT_OK : DIGMO_EXIT_FIRMWARE;
}

/* Wait ms, ignoring frames. Returns a DIGMO_EXIT_*; *stop is set on Ctrl+C. */
static int wait_interval(link_t *l, int ms, bool *stop)
{
    uint64_t end = l->t->now_ms(l->t) + (uint64_t)ms;
    link_frame_t f;
    for (;;) {
        uint64_t now = l->t->now_ms(l->t);
        if (now >= end) {
            return DIGMO_EXIT_OK;
        }
        int st = link_next(l, &f, (int)(end - now));
        if (st == LINK_INTR) {
            *stop = true;
            return DIGMO_EXIT_OK;
        }
        if (st == LINK_IO) {
            return DIGMO_EXIT_PORT;
        }
    }
}

int cmd_stats(link_t *l, const cmd_ctx_t *c, FILE *out, const stats_opts_t *o)
{
    int rc;
    if (o->reset) {
        const uint8_t req[] = {KISS_HW_STATS, 0x02};
        link_frame_t f;
        int st = link_request(l, 0, req, sizeof req, KISS_HW_STATS, 0x02, &f, c->timeout_ms);
        if (st != LINK_OK) {
            return link_status_to_exit(st);
        }
        fprintf(out, "statistics reset\n");
        return DIGMO_EXIT_OK;
    }
    rc = check_format(l, c);
    if (rc != DIGMO_EXIT_OK) {
        if (rc == DIGMO_EXIT_FIRMWARE) {
            fprintf(out, "unsupported statistics format\n");
        }
        return rc;
    }
    static stat_rec_t a[STATS_MAX], b[STATS_MAX];
    stat_rec_t *cur = a, *prev = b;
    size_t n = 0, nprev = 0;
    for (;;) {
        rc = stats_fetch(l, c, cur, STATS_MAX, &n);
        if (rc != DIGMO_EXIT_OK) {
            return digmo_interrupted ? DIGMO_EXIT_OK : rc;
        }
        if (o->watch_s > 0 && o->clear_screen) {
            fputs("\x1b[H\x1b[2J", out);
        }
        stats_render(out, cur, n, prev, nprev, o->raw);
        if (o->watch_s <= 0) {
            return DIGMO_EXIT_OK;
        }
        fflush(out);
        stat_rec_t *t = cur;
        cur = prev;
        prev = t;
        nprev = n;
        bool stop = false;
        rc = wait_interval(l, o->watch_s * 1000, &stop);
        if (rc != DIGMO_EXIT_OK || stop) {
            return rc;
        }
    }
}
