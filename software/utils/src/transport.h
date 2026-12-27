/* Byte transport to the modem: the serial port in production, a simulated modem in tests. */
#ifndef DIGMO_TRANSPORT_H
#define DIGMO_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

typedef struct transport transport_t;
struct transport {
    int (*write)(transport_t *t, const uint8_t *buf, size_t n);  /* 0 ok, -1 error */
    /* bytes read; 0 = timeout (or digmo_interrupted set); -1 = error/hang-up */
    long (*read)(transport_t *t, uint8_t *buf, size_t max, int timeout_ms);
    uint64_t (*now_ms)(transport_t *t);                          /* monotonic */
    void (*close)(transport_t *t);
};

#endif
