#include "rx_meter.h"

#include <string.h>

/* Nominal upward thresholds (int16 full-scale = 32768) and -1.5 dB (~0.84x) downward thresholds. */
#define RMS_LOW_UP    655u   /*  2.0 % FS */
#define RMS_LOW_DN    550u
#define RMS_OK_UP     2621u  /*  8.0 % FS */
#define RMS_OK_DN     2200u
#define RMS_HIGH_UP   7209u  /* 22.0 % FS */
#define RMS_HIGH_DN   6055u
#define RMS_CLIP_UP   10486u /* 32.0 % FS */
#define RMS_CLIP_DN   8808u

#define PEAK_LOW_UP   2621u  /*  8.0 % FS */
#define PEAK_LOW_DN   2200u
#define PEAK_HIGH_UP  24576u /* 75.0 % FS */
#define PEAK_HIGH_DN  20640u
#define PEAK_CLIP_UP  29491u /* 90.0 % FS */
#define PEAK_CLIP_DN  24770u

static void reset_window(rx_meter_t *m)
{
    m->sum_abs = 0u;
    m->sample_count = 0u;
    m->win_peak = 0u;
    m->blocks = 0u;
    m->win_clipped = false;
}

void rx_meter_init(rx_meter_t *m)
{
    memset(m, 0, sizeof *m);
    m->zone = RX_METER_SILENT;
}

void rx_meter_samples(rx_meter_t *m, const int16_t *samples, size_t n)
{
    uint64_t sum = m->sum_abs;
    for (size_t i = 0; i < n; i++) {
        int32_t v = samples[i];
        sum += (uint32_t)(v < 0 ? -v : v);
    }
    m->sum_abs = sum;
    m->sample_count += (uint32_t)n;
}

/* Classify using upward thresholds for zones above cur and downward (-1.5 dB) thresholds for
 * keeping cur or falling below it. */
static rx_meter_zone_t classify(rx_meter_zone_t cur, uint32_t rms, uint16_t peak, bool clipped)
{
    const uint32_t rms_clip = cur >= RX_METER_CLIP ? RMS_CLIP_DN : RMS_CLIP_UP;
    const uint16_t pk_clip = cur >= RX_METER_CLIP ? PEAK_CLIP_DN : PEAK_CLIP_UP;
    if (clipped || peak >= pk_clip || rms >= rms_clip) {
        return RX_METER_CLIP;
    }
    const uint32_t rms_high = cur >= RX_METER_HIGH ? RMS_HIGH_DN : RMS_HIGH_UP;
    const uint16_t pk_high = cur >= RX_METER_HIGH ? PEAK_HIGH_DN : PEAK_HIGH_UP;
    if (peak >= pk_high || rms >= rms_high) {
        return RX_METER_HIGH;
    }
    const uint32_t rms_ok = cur >= RX_METER_OK ? RMS_OK_DN : RMS_OK_UP;
    if (rms >= rms_ok) {
        return RX_METER_OK;
    }
    const uint32_t rms_low = cur >= RX_METER_LOW ? RMS_LOW_DN : RMS_LOW_UP;
    const uint16_t pk_low = cur >= RX_METER_LOW ? PEAK_LOW_DN : PEAK_LOW_UP;
    if (rms >= rms_low || peak >= pk_low) {
        return RX_METER_LOW;
    }
    return RX_METER_SILENT;
}

bool rx_meter_block(rx_meter_t *m, uint16_t raw_peak, bool clipped, rx_meter_zone_t *zone)
{
    if (raw_peak > m->win_peak) {
        m->win_peak = raw_peak;
    }
    m->win_clipped = m->win_clipped || clipped;
    if (++m->blocks < RX_METER_WINDOW_BLOCKS) {
        return false;
    }

    uint32_t mad = m->sample_count > 0u ? (uint32_t)(m->sum_abs / m->sample_count) : 0u;
    uint32_t rms_est = (mad * 5u) / 4u; /* 1.25 * MAD ~= Gaussian RMS */
    rx_meter_zone_t next = classify(m->zone, rms_est, m->win_peak, m->win_clipped);

    if (next == RX_METER_CLIP) {
        m->clip_hold = RX_METER_CLIP_HOLD_WIN - 1u;
        m->zone = RX_METER_CLIP;
    } else if (m->clip_hold > 0u) {
        m->clip_hold--;
        m->zone = RX_METER_CLIP;
    } else {
        m->zone = next;
    }

    if (zone != NULL) {
        *zone = m->zone;
    }
    reset_window(m);
    return true;
}

void rx_meter_leds(rx_meter_zone_t zone, bool *dcd, bool *rx, bool *err)
{
    bool d = false, r = false, e = false;
    switch (zone) {
    case RX_METER_SILENT:
        break;
    case RX_METER_LOW:
        d = true;
        break;
    case RX_METER_OK:
        r = true;
        break;
    case RX_METER_HIGH:
        r = true;
        e = true;
        break;
    case RX_METER_CLIP:
        e = true;
        break;
    }
    if (dcd != NULL) {
        *dcd = d;
    }
    if (rx != NULL) {
        *rx = r;
    }
    if (err != NULL) {
        *err = e;
    }
}
