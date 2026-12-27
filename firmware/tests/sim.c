#include "sim.h"

#include "afsk_mod.h"
#include "hdlc.h"
#include "test_util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIM_MAX_FRAME 340u
#define SIM_BITS_CAP HDLC_TX_MAX_BITS(SIM_MAX_FRAME, 64u, 64u)

static uint8_t g_sim_bits[(SIM_BITS_CAP + 7u) / 8u];
static uint32_t g_frame_rng = 0x2468ACE1u;

static uint32_t frame_rng(void)
{
    uint32_t x = g_frame_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return g_frame_rng = x;
}

static size_t put_zeros(int16_t *out, size_t pos, size_t n, size_t cap)
{
    while (n-- > 0 && pos < cap) {
        out[pos++] = 0;
    }
    return pos;
}

static size_t put_bits(const sim_cfg_t *cfg, const uint8_t *bits, size_t nbits, int16_t *out,
                       size_t pos, size_t cap)
{
    afsk_mod_t m;
    afsk_mod_cfg_t mc = AFSK_MOD_CFG_DEFAULT(cfg->fs);
    mc.baud = cfg->baud * cfg->baud_scale;
    mc.mark_hz = cfg->mark_hz + cfg->freq_offset_hz;
    mc.space_hz = cfg->space_hz + cfg->freq_offset_hz;
    mc.amplitude = cfg->amplitude;
    mc.space_gain = cfg->space_gain;
    afsk_mod_init(&m, &mc);
    afsk_mod_start(&m, bits, nbits);
    while (pos < cap) {
        size_t got = afsk_mod_fill(&m, out + pos, cap - pos);
        pos += got;
        if (got == 0) {
            break;
        }
    }
    return pos;
}

static void add_noise(const sim_cfg_t *cfg, int16_t *out, size_t n)
{
    rng_seed(cfg->seed);
    for (size_t i = 0; i < n; i++) {
        float v = (float)out[i] + cfg->dc_offset;
        if (cfg->noise_sigma > 0.0f) {
            v += cfg->noise_sigma * rng_gauss();
        }
        if (v > 32767.0f) {
            v = 32767.0f;
        } else if (v < -32768.0f) {
            v = -32768.0f;
        }
        out[i] = (int16_t)lrintf(v);
    }
}

size_t sim_build(const sim_cfg_t *cfg, const uint8_t *const *frames, const size_t *lens,
                 size_t nframes, int16_t *out, size_t cap)
{
    size_t pos = put_zeros(out, 0, cfg->lead_samples, cap);
    for (size_t f = 0; f < nframes; f++) {
        size_t nbits = hdlc_tx_encode(frames[f], lens[f], cfg->flags_before, cfg->flags_after,
                                      g_sim_bits, SIM_BITS_CAP);
        if (nbits == 0) {
            /* test-only code: never let a negative test pass on a silently dropped frame */
            fprintf(stderr, "sim_build: frame %zu (len %zu) does not encode\n", f, lens[f]);
            abort();
        }
        pos = put_bits(cfg, g_sim_bits, nbits, out, pos, cap);
        if (f + 1 < nframes) {
            pos = put_zeros(out, pos, cfg->gap_samples, cap);
        }
    }
    pos = put_zeros(out, pos, cfg->tail_samples, cap);
    add_noise(cfg, out, pos);
    return pos;
}

size_t sim_build_bits(const sim_cfg_t *cfg, const uint8_t *bits, size_t nbits, int16_t *out,
                      size_t cap)
{
    size_t pos = put_zeros(out, 0, cfg->lead_samples, cap);
    pos = put_bits(cfg, bits, nbits, out, pos, cap);
    pos = put_zeros(out, pos, cfg->tail_samples, cap);
    add_noise(cfg, out, pos);
    return pos;
}

static void put_call(uint8_t *a, uint8_t ssid_byte)
{
    static const char alnum[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    unsigned n = 4u + frame_rng() % 3u; /* 4..6 characters, space padded */
    for (unsigned i = 0; i < 6; i++) {
        char c = i < n ? alnum[frame_rng() % 36u] : ' ';
        a[i] = (uint8_t)((uint8_t)c << 1);
    }
    a[6] = ssid_byte;
}

void sim_random_frame(uint8_t *buf, size_t len)
{
    if (len < 16) {
        memset(buf, 0, len);
        return;
    }
    put_call(buf, (uint8_t)(0xE0u | ((frame_rng() % 16u) << 1)));      /* destination */
    put_call(buf + 7, (uint8_t)(0x61u | ((frame_rng() % 16u) << 1))); /* source, last */
    buf[14] = 0x03u;
    buf[15] = 0xF0u;
    for (size_t i = 16; i < len; i++) {
        buf[i] = (uint8_t)frame_rng();
    }
}
