/* Statistics command (C4 00 / C4 01 / C4 02): one-shot, --watch and --reset. */
#ifndef DIGMO_CMD_STATS_H
#define DIGMO_CMD_STATS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "cmd.h"
#include "link.h"

typedef struct {
    uint8_t id;
    uint32_t value;
} stat_rec_t;

/* Sends C4 01 and collects record frames until one holds fewer than 40 records; a frame of
   exactly 40 is followed by a wait for the next (timeout after at least one frame = done).
   Prints nothing. Returns a DIGMO_EXIT_*; *n is the record count. */
int stats_fetch(link_t *l, const cmd_ctx_t *c, stat_rec_t *out, size_t max, size_t *n);

/* prev/nprev: previous snapshot for " +N" counter deltas (nprev 0 = none). raw: plain
   "<id> <name> <value>" lines, no derived values and no deltas. */
void stats_render(FILE *out, const stat_rec_t *cur, size_t n, const stat_rec_t *prev,
                  size_t nprev, bool raw);

typedef struct {
    int watch_s;  /* > 0: repeat every watch_s seconds until Ctrl+C */
    bool reset;
    bool raw;
    bool clear_screen;
} stats_opts_t;

int cmd_stats(link_t *l, const cmd_ctx_t *c, FILE *out, const stats_opts_t *o);

#endif
