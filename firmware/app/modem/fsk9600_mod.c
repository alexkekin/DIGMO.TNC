#include "fsk9600_mod.h"

#include <string.h>

/* Precomputed 5-symbol Gaussian BT=0.5 baseband shaping table at 48 kHz (5 samples/bit).
 * Index hist (0..31): bit 0 is newest symbol, bit 2 is current center symbol, bit 4 is oldest;
 * bit=1 maps to +1, bit=0 maps to -1. Unity DC gain per phase = +-16000 counts. */
static const int16_t g_gauss_lut[32][FSK9600_SPB] = {
    { -16000, -16000, -16000, -16000, -16000 },
    { -16000, -16000, -16000, -16000, -15999 },
    { -15989, -15868, -15053, -11878,  -4706 },
    { -15989, -15868, -15053, -11878,  -4705 },
    {   4694,  11746,  14106,  11746,   4694 },
    {   4694,  11746,  14106,  11746,   4695 },
    {   4705,  11878,  15053,  15868,  15989 },
    {   4705,  11878,  15053,  15868,  15989 },
    {  -4706, -11878, -15053, -15868, -15989 },
    {  -4706, -11878, -15053, -15868, -15989 },
    {  -4695, -11746, -14106, -11746,  -4695 },
    {  -4695, -11746, -14106, -11746,  -4694 },
    {  15989,  15868,  15053,  11878,   4705 },
    {  15989,  15868,  15053,  11878,   4706 },
    {  15999,  16000,  16000,  16000,  15999 },
    {  15999,  16000,  16000,  16000,  16000 },
    { -15999, -16000, -16000, -16000, -16000 },
    { -15999, -16000, -16000, -16000, -15999 },
    { -15989, -15868, -15053, -11878,  -4706 },
    { -15989, -15868, -15053, -11878,  -4705 },
    {   4695,  11746,  14106,  11746,   4694 },
    {   4695,  11746,  14106,  11746,   4695 },
    {   4706,  11878,  15053,  15868,  15989 },
    {   4706,  11878,  15053,  15868,  15989 },
    {  -4705, -11878, -15053, -15868, -15989 },
    {  -4705, -11878, -15053, -15868, -15989 },
    {  -4694, -11746, -14106, -11746,  -4695 },
    {  -4694, -11746, -14106, -11746,  -4694 },
    {  15989,  15868,  15053,  11878,   4705 },
    {  15989,  15868,  15053,  11878,   4706 },
    {  16000,  16000,  16000,  16000,  15999 },
    {  16000,  16000,  16000,  16000,  16000 },
};

void fsk9600_mod_init(fsk9600_mod_t *m)
{
    memset(m, 0, sizeof *m);
    m->gain_q15 = 32768;
    m->scramble = true;
}

void fsk9600_mod_set_amplitude(fsk9600_mod_t *m, float amplitude)
{
    if (amplitude < 0.0f) {
        amplitude = 0.0f;
    } else if (amplitude > 32767.0f) {
        amplitude = 32767.0f;
    }
    m->gain_q15 = (int32_t)(amplitude * (32768.0f / FSK9600_AMPLITUDE) + 0.5f);
}

void fsk9600_mod_set_scramble(fsk9600_mod_t *m, bool on)
{
    m->scramble = on;
}

void fsk9600_mod_start(fsk9600_mod_t *m, const uint8_t *bits, size_t nbits)
{
    m->bits = bits;
    m->nbits = nbits;
    m->idx = 0u;
    m->lfsr = 0u;
    m->nrzi = 0u;
    m->hist = 0u;
    m->sub = 0u;
    m->active = nbits > 0u;
}

void fsk9600_mod_continue(fsk9600_mod_t *m, const uint8_t *bits, size_t nbits)
{
    m->bits = bits;
    m->nbits = nbits;
    m->idx = 0u;
    m->active = nbits > 0u;
}

size_t fsk9600_mod_fill(fsk9600_mod_t *m, int16_t *out, size_t n)
{
    size_t k = 0u;
    while (k < n && m->active) {
        if (m->sub == 0u) {
            if (m->idx >= m->nbits) {
                m->active = false;
                break;
            }
            uint32_t bit = (uint32_t)((m->bits[m->idx >> 3] >> (m->idx & 7u)) & 1u);
            m->idx++;
            if (bit == 0u) {
                m->nrzi ^= 1u;
            }
            uint32_t sym;
            if (m->scramble) {
                sym = (uint32_t)m->nrzi ^ ((m->lfsr >> 11) & 1u) ^ ((m->lfsr >> 16) & 1u);
                m->lfsr = ((m->lfsr << 1) | sym) & 0x1FFFFu;
            } else {
                sym = m->nrzi;
            }
            m->hist = (uint8_t)(((m->hist << 1) | sym) & 0x1Fu);
        }
        int32_t s = ((int32_t)g_gauss_lut[m->hist][m->sub] * m->gain_q15) >> 15;
        if (s > 32767) {
            s = 32767;
        } else if (s < -32768) {
            s = -32768;
        }
        out[k++] = (int16_t)s;
        m->sub++;
        if (m->sub >= FSK9600_SPB) {
            m->sub = 0u;
        }
    }
    return k;
}

bool fsk9600_mod_busy(const fsk9600_mod_t *m)
{
    return m->active;
}
