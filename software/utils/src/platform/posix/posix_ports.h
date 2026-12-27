#ifndef DIGMO_POSIX_PORTS_H
#define DIGMO_POSIX_PORTS_H

#include <stddef.h>

#include "platform.h"

/* plat_list_ports with a configurable sysfs root (tests); entries sorted by port number. */
size_t posix_list_ports_in(const char *sysfs_root, plat_port_t *out, size_t max);

#endif
