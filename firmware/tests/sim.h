/* Test signal builder (PC tests only): HDLC-encoded frames -> AFSK -> noise/DC -> int16. */
#ifndef SIM_H
#define SIM_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    float fs;          /* sample rate, Hz */
    float baud;        /* nominal baud (1200 or 300) */
    float mark_hz, space_hz; /* nominal tones */
    float freq_offset_hz;    /* added to both tones (tuning error) */
    float baud_scale;  /* modulator baud = baud * baud_scale */
    float amplitude;   /* mark peak, int16 counts */
    float space_gain;  /* space amplitude = amplitude * space_gain (twist) */
    float noise_sigma; /* Gaussian noise sigma, int16 counts, over the whole output */
    float dc_offset;   /* constant added to every sample, int16 counts */
    unsigned flags_before, flags_after; /* per frame, see hdlc_tx_encode */
    size_t lead_samples, gap_samples, tail_samples; /* signal-free stretches */
    uint32_t seed;     /* noise RNG seed */
} sim_cfg_t;

/* Default config at fs: amplitude 16000, no twist, no noise, no DC, 30 flags before,
 * 2 after, no lead/gap/tail; 1200 baud, tones 1200/2200 Hz. */
#define SIM_CFG_DEFAULT(fs_) \
    { (fs_), 1200.0f, 1200.0f, 2200.0f, 0.0f, 1.0f, 16000.0f, 1.0f, 0.0f, 0.0f, 30u, 2u, 0u, 0u, 0u, 1u }

/* Same defaults at 300 baud, tones 1600/1800 Hz. */
#define SIM_CFG_300(fs_) \
    { (fs_), 300.0f, 1600.0f, 1800.0f, 0.0f, 1.0f, 16000.0f, 1.0f, 0.0f, 0.0f, 30u, 2u, 0u, 0u, 0u, 1u }

/* Encode each frame with hdlc_tx_encode, modulate it with afsk_mod (one modulator
 * run per frame, each starting on mark), put lead samples before the first frame,
 * gap samples between frames and tail samples after the last one, then add Gaussian
 * noise and DC to everything and saturate to int16. Returns the number of samples
 * written; output is truncated at cap. Aborts if a frame does not encode (too long).
 * NOTE: reseeds the shared test_util RNG with cfg->seed (also sim_build_bits). */
size_t sim_build(const sim_cfg_t *cfg, const uint8_t *const *frames, const size_t *lens,
                 size_t nframes, int16_t *out, size_t cap);

/* Same, for a raw data-bit stream (packed LSB-first, before NRZI) instead of frames:
 * lead, the modulated bits, tail. flags_before/after and gap_samples are ignored. */
size_t sim_build_bits(const sim_cfg_t *cfg, const uint8_t *bits, size_t nbits, int16_t *out,
                      size_t cap);

/* Fill buf with a plausible AX.25 UI frame without FCS: 14 address bytes (two
 * shifted callsigns, last address byte has the extension bit set), control 0x03,
 * PID 0xF0, random info. len must be >= 16. Uses a private deterministic RNG. */
void sim_random_frame(uint8_t *buf, size_t len);

#endif
