/* Operating-system services; implemented in platform/posix (Task 11) and platform/win32. */
#ifndef DIGMO_PLATFORM_H
#define DIGMO_PLATFORM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include "transport.h"

typedef struct {
    char path[96];  /* what -p takes: COM5, /dev/ttyACM0 */
    char desc[96];
} plat_port_t;

/* Candidate ports, VID 0483 / PID 5740 only. Returns the count (at most max). */
size_t plat_list_ports(plat_port_t *out, size_t max);
/* Opens and configures a serial port. NULL on error, with a message in err. */
transport_t *plat_serial_open(const char *path, char *err, size_t errlen);
/* Ctrl+C sets digmo_interrupted = 1. */
void plat_install_interrupt(void);
bool plat_isatty(FILE *f);
void plat_enable_ansi(void);          /* no-op on POSIX */
void plat_timestamp(char out[13]);    /* "HH:MM:SS.mmm" */
void plat_datetime(char out[20]);     /* "YYYY-MM-DD HH:MM:SS" */
void plat_sleep_ms(int ms);           /* returns early on Ctrl+C where the OS allows */

#endif
