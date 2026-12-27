/*
 * KISS link to the modem over a transport: sends SetHardware and parameter frames, decodes the
 * modem's frames (firmware kiss.c) into a small queue and waits for a given SetHardware reply,
 * skipping data frames that arrive meanwhile.
 */
#ifndef DIGMO_LINK_H
#define DIGMO_LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "kiss.h"
#include "transport.h"

enum { LINK_OK = 0, LINK_TIMEOUT = -1, LINK_IO = -2, LINK_INTR = -3 };

typedef struct {
    uint8_t port;
    uint8_t cmd;  /* low nibble of the KISS command byte */
    size_t len;   /* data length, the command byte excluded */
    uint8_t data[KISS_MAX_DATA];
} link_frame_t;

#define LINK_QUEUE   8u
#define LINK_RX_BUF  512u

typedef struct link {
    /* private */
    transport_t *t;
    FILE *trace;
    kiss_dec_t dec;
    link_frame_t q[LINK_QUEUE];
    unsigned q_head, q_count;
    uint8_t rx[LINK_RX_BUF]; /* bytes read but not fed yet (queue was full) */
    size_t rx_off, rx_len;
    uint32_t skipped_data;
    /* set by a command that already told the user why it failed; app.c then adds no generic
       message for exit 2/3 */
    bool explained;
} link_t;

/* trace: NULL, or a stream that gets "> 06 0D" / "< 06 0D 00 03" per frame (-v). */
void link_init(link_t *l, transport_t *t, FILE *trace);

/* SetHardware frame (command 6) on port; LINK_OK or LINK_IO. */
int link_send_hw(link_t *l, uint8_t port, const uint8_t *data, size_t n);

/* Standard KISS parameter (cmd 1..5) with one value byte; LINK_OK or LINK_IO. */
int link_send_param(link_t *l, uint8_t port, uint8_t cmd, uint8_t value);

/* Next frame of any kind, waiting at most timeout_ms (0: only what is already there). */
int link_next(link_t *l, link_frame_t *f, int timeout_ms);

/* Next SetHardware reply on `port` whose data[0] == first (and data[1] == second if
   second >= 0); data frames and other replies are skipped (data frames counted). */
int link_wait_hw(link_t *l, uint8_t port, uint8_t first, int second, link_frame_t *f,
                 int timeout_ms);

/* send_hw + wait_hw. */
int link_request(link_t *l, uint8_t port, const uint8_t *req, size_t n, uint8_t first,
                 int second, link_frame_t *f, int timeout_ms);

/* Read and discard everything for ms (stops early on an error or Ctrl+C). */
void link_drain(link_t *l, int ms);

/* Data frames skipped by link_wait_hw. */
uint32_t link_skipped_data(const link_t *l);

#endif
