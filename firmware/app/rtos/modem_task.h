/*
 * The modem task: one ADC block per DMA notification -> adc_conv -> modem_rx_process, LEDs from
 * the receive callbacks, then the transmit state machine (CSMA, PTT, DAC half, test tone);
 * watchdog check-in only for a real block. Statistics are kept in
 * modem_task_stats for the debugger (later: over KISS).
 */
#ifndef MODEM_TASK_H
#define MODEM_TASK_H

#include <stdbool.h>
#include <stdint.h>

#include "load_stats.h"
#include "modem_tx.h"

typedef struct {
    load_stats_t load;      /* CPU % = cycles / 168000 (one 1 ms block at 168 MHz) */
    uint32_t clipped;       /* cumulative clipped ADC samples */
    uint16_t peak;          /* loudest |sample| of the last second (int16 scale, max 32768) */
    uint32_t rx_dropped;        /* modem_rx: bad frames not reported */
    uint32_t rx_duplicates;     /* modem_rx: duplicate good frames not reported */
    uint32_t rx_fx25_ok;        /* modem_rx: FX.25 codewords decoded cleanly */
    uint32_t rx_fx25_err_bytes; /* modem_rx: FX.25 RS-corrected error bytes */
    uint32_t rx_fx25_bad;       /* modem_rx: FX.25 uncorrectable tag matches */
    modem_tx_stats_t tx;    /* transmit state machine (copied once a second) */
    uint32_t tx_underruns;  /* blocks missed while PTT was on (a DAC half played twice) */
    uint32_t dac_underruns; /* DAC DMA underruns (DAC restarted) */
    uint32_t rx_during_tx;  /* frames not reported: received during the receive mute */
    uint32_t rx_good[MODEM_SPEED_COUNT]; /* frames with a good FCS reported, per speed */
    uint32_t rx_bad[MODEM_SPEED_COUNT];  /* frames with a bad FCS reported, per speed */
    uint32_t adjust_ignored; /* ADJUST_INPUT_LEVELS requests ignored (PTT on) */
    uint32_t adjust_silent;  /* ADJUST_INPUT_LEVELS runs that kept the gain: silent input */
    uint32_t stage_bpf;     /* average cycles per block: 1200 input band-pass (instrumentation) */
    uint32_t stage_1200;    /* average cycles per block: 1200 demods, HDLC, callbacks */
    uint32_t stage_300;     /* average cycles per block: decim4 and the 300 path */
    uint32_t stage_9600;    /* average cycles per block: 9600 G3RUH demod and HDLC */
    uint32_t stage_m17;     /* average cycles per block: M17 4FSK demod, Viterbi, bridge */
    uint16_t stack_modem;   /* stack high-water marks, words left */
    uint16_t stack_io;
    uint16_t stack_idle;
} modem_task_stats_t;

extern modem_task_stats_t modem_task_stats;

/* Body of the modem task; never returns. */
void modem_task_run(void);

/* True while RX level setup mode (LED meter) is active. Safe to call from io_task. */
bool modem_task_meter_active(void);

#endif /* MODEM_TASK_H */
