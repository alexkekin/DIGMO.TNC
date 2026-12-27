/* VID/PID filter and ordering for platform port scans (used by macOS discovery). */
#include <stdio.h>
#include <string.h>

#include "port_pick.h"

#define DIGMO_VID 0x0483u
#define DIGMO_PID 0x5740u

size_t port_pick(const port_cand_t *c, size_t n, plat_port_t *out, size_t max)
{
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        if (c[i].vid != DIGMO_VID || c[i].pid != DIGMO_PID)
            continue;
        /* insertion into the sorted output; when full, keep the smallest paths */
        size_t pos = k;
        while (pos > 0 && strcmp(out[pos - 1].path, c[i].path) > 0)
            pos--;
        if (pos >= max)
            continue;
        size_t last = k < max ? k : max - 1;
        for (size_t j = last; j > pos; j--)
            out[j] = out[j - 1];
        snprintf(out[pos].path, sizeof out[pos].path, "%s", c[i].path);
        snprintf(out[pos].desc, sizeof out[pos].desc, "%s", c[i].desc);
        if (k < max)
            k++;
    }
    return k;
}
