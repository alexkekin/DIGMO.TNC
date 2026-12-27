/* Device identity check after opening the port. */
#ifndef DIGMO_DEVICE_H
#define DIGMO_DEVICE_H

#include <stdio.h>

#include "link.h"

typedef struct {
    char hw[64];
    char fw[32];
} device_info_t;

/* Drain 100 ms; GET_HARDWARE_VERSION (must start "DIGMO.TNC" -> else DIGMO_EXIT_NOT_DIGMO,
   with a message on err); GET_FIRMWARE_VERSION, warn on `err` if != KISS_HW_FW_VERSION.
   Returns a DIGMO_EXIT_*; a timeout or I/O error is not reported on err (the caller says
   which port). err and port (used in the
   not-a-DIGMO message) may be NULL. */
int device_check(link_t *l, device_info_t *info, int timeout_ms, FILE *err, const char *port);

/* LINK_OK -> 0, LINK_TIMEOUT -> 3, LINK_IO -> 2, LINK_INTR -> 3. */
int link_status_to_exit(int link_status);

#endif
