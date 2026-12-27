#ifndef DIGMO_PORT_PICK_H
#define DIGMO_PORT_PICK_H

#include <stddef.h>

#include "platform.h"

/* A serial port found by a platform scan, before filtering. */
typedef struct {
    char path[96];
    char desc[96];
    unsigned vid, pid;
} port_cand_t;

/* Keeps candidates with VID 0x0483 and PID 0x5740, sorted by path (strcmp), at most max;
   returns the number written to out. */
size_t port_pick(const port_cand_t *c, size_t n, plat_port_t *out, size_t max);

#endif
