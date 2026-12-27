/*
 * RX audio level meter for the carrier-board LED setup mode (HAL-free).
 *
 * Accumulates the mean absolute value (MAD) of band-pass filtered samples (800-2600 Hz from
 * bpf_fir) over RX_METER_WINDOW_BLOCKS 1 ms blocks, converts to an RMS estimate (1.25 * MAD),
 * and combines it with raw ADC peak/clipping to classify the input into 5 LED zones with
 * +-1.5 dB hysteresis and a 400 ms red clip hold.
 */
#ifndef RX_METER_H
#define RX_METER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define RX_METER_WINDOW_BLOCKS 100u /* 100 ms at 1 ms per block */
#define RX_METER_CLIP_HOLD_WIN 4u   /* 400 ms minimum red hold after overload/clipping */

typedef enum {
    RX_METER_SILENT = 0,
    RX_METER_LOW,
    RX_METER_OK,
    RX_METER_HIGH,
    RX_METER_CLIP
} rx_meter_zone_t;

typedef struct {
    uint64_t sum_abs;
    uint32_t sample_count;
    uint16_t win_peak;
    uint16_t blocks;
    bool win_clipped;
    rx_meter_zone_t zone;
    uint8_t clip_hold; /* remaining windows to hold RX_METER_CLIP */
} rx_meter_t;

void rx_meter_init(rx_meter_t *m);

/* Feed in-band (BPF) samples from the current block. */
void rx_meter_samples(rx_meter_t *m, const int16_t *samples, size_t n);

/* Close one 1 ms block with the raw ADC block peak and clip flag. Returns true when a 100 ms
 * window completes and writes the updated LED zone to *zone (if non-NULL). */
bool rx_meter_block(rx_meter_t *m, uint16_t raw_peak, bool clipped, rx_meter_zone_t *zone);

/* Map a zone to the three carrier-board level LEDs (DCD yellow, RX green, ERROR red). */
void rx_meter_leds(rx_meter_zone_t zone, bool *dcd, bool *rx, bool *err);

#endif /* RX_METER_H */
