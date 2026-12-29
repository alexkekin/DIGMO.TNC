/*
 * The io task: KISS over USB CDC (port 0 only). Received frames posted by the modem task go to
 * the host as KISS port 0 data frames; host input is decoded (parameters stored, data frames
 * queued for the modem task, SetHardware requests go to the kiss_hw dispatcher, whose audio ops
 * run in the modem task). Also the LED tick and the watchdog check-in every 10 ms.
 * Digipeater mode (jumper closed at start and a digipeater callsign stored): host input is read
 * and dropped unparsed; good received frames go through the digipeater and its repeats are queued
 * for transmission on port 0 at the configured modem speed (not sent to the host). Jumper closed
 * without a callsign: normal mode, ERROR LED flashes every 2 s.
 * Counters in kiss_stats for the debugger.
 */
#ifndef IO_TASK_H
#define IO_TASK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "kiss.h"
#include "kiss_hw.h"
#include "kiss_link.h"
#include "modem_rx.h"

typedef struct {
    kiss_link_stats_t link;      /* frames to the host: sent / dropped */
    kiss_dec_stats_t host;       /* KISS input from the host */
    uint32_t frames_queued;      /* good frames posted by the modem task */
    uint32_t drop_pool_full;     /* no free slot or queue full (or oversize) */
    uint32_t host_bytes_dropped; /* USB input that did not fit the StreamBuffer */
    uint32_t tx_queued;          /* host data frames queued for transmission */
    uint32_t tx_drop_full;       /* host data frames dropped: TX pool or queue full */
    uint32_t hw_ops;             /* SetHardware ops queued for the modem task */
    uint32_t hw_ops_dropped;     /* ops lost: op queue full */
    uint32_t hw_unknown;         /* SetHardware requests not answered (unknown or unsupported) */
    uint32_t hw_short;           /* SetHardware requests missing an argument */
    uint32_t reply_dropped;      /* reply frames lost: batch full or link drop */
    uint32_t saves;              /* settings saved to flash */
    uint32_t save_errors;        /* settings saves that failed */
    uint32_t digi_repeated;      /* digipeater: frames queued for retransmission */
    uint32_t digi_dupes;         /* digipeater: repeats suppressed as duplicates */
    uint32_t digi_drop_full;     /* digipeater: repeats dropped, TX pool or queue full */
    uint32_t host_bytes_ignored; /* digipeater mode: host bytes dropped unparsed */
    uint32_t safe_refused;       /* safe mode: refused KISS data frames and SetHardware
                                    ops needing the modem task (save, tones, level, auto-gain,
                                    twist, receiver reset) */
    /* Bluetooth BM78 counters and gauges (rev 3.0) */
    uint32_t bt_present;
    uint32_t bt_connected;
    uint32_t bt_tx_sent;
    uint32_t bt_rx_bytes;
    uint32_t bt_drop_full;
    uint32_t bt_link_stalls;
    uint32_t bt_uart_errors;
} kiss_stats_t;

extern kiss_stats_t kiss_stats;

/* Pools, queues, decoder, dispatcher; settings loaded from flash. Before the scheduler starts. */
void io_task_init(void);

/* Body of the io task; never returns. */
void io_task_run(void);

/* Modem task context: copy the frame (without FCS) into a slot and post it to the io task.
 * Never blocks; drops and counts when no slot is free. fcs_ok false: PASSALL frame or decoded
 * during RX level setup mode (never digipeated). */
void io_task_post_frame(uint8_t port, const uint8_t *frame, size_t len, bool fcs_ok);

/* Modem task: copy of the KISS parameters (port 0). */
void io_task_get_params(kiss_params_t out[KISS_PORTS]);

/* Modem task: head of the transmit FIFO (false if empty); data stays valid until the pop. */
bool io_task_tx_peek(uint8_t *port, const uint8_t **data, size_t *len);

/* Modem task: drop the head of the transmit FIFO and free its slot. */
void io_task_tx_pop(void);

/* Modem task: the next SetHardware op from the host, if any. src identifies the requesting link. */
bool io_task_take_op(uint8_t *port, uint8_t *src, kiss_hw_op_t *op, uint16_t *arg);

/* Modem task: result of an op for the host (len <= 8); false if the result queue is full.
 * Wakes the io task. src routes the reply strictly to the requesting link. */
bool io_task_post_op_result(uint8_t port, uint8_t src, kiss_hw_res_t res, const uint8_t *data,
                            size_t len);

/* Modem task: copy of the hardware settings (gains, twists, passall). */
void io_task_get_hw(tnc_hw_t *out);

/* Modem task: enqueue a raw FX.25 codeword for Reed-Solomon decoding in io_task.
 * Non-blocking; returns false if the small static job ring is full. */
bool io_task_post_fx25(const uint8_t *cw, uint8_t n, uint8_t k, uint8_t nroots);

/* Read FX.25 decoder counters maintained by io_task. */
void io_task_get_fx25_stats(uint32_t *ok, uint32_t *err_bytes, uint32_t *bad);

#endif /* IO_TASK_H */
