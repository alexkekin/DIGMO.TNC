/* Frame monitor: prints every received frame on port 0 until Ctrl+C or an I/O error. */
#ifndef DIGMO_CMD_MONITOR_H
#define DIGMO_CMD_MONITOR_H

#include <stdbool.h>
#include <stdio.h>

#include "device.h"
#include "link.h"

typedef struct {
    FILE *log;                 /* NULL = screen only; opened by the caller in append mode */
    bool hex, all;
    const char *port_name;     /* for the log header */
    const device_info_t *dev;  /* for the log header */
    void (*timestamp)(char out[13]);   /* "HH:MM:SS.mmm"; plat_timestamp in production */
    void (*datetime)(char out[20]);    /* "YYYY-MM-DD HH:MM:SS" */
} monitor_opts_t;

/* Returns 0 on Ctrl+C, 2 (DIGMO_EXIT_PORT) on an I/O error, 5 (DIGMO_EXIT_FILE) when the log cannot be written; the summary is printed either way. */
int cmd_monitor(link_t *l, FILE *out, const monitor_opts_t *o);

#endif
