#include "afsk_mod.h"

#include <string.h>

void afsk_mod_init(afsk_mod_t *m, const afsk_mod_cfg_t *cfg)
{
    memset(m, 0, sizeof *m);
    m->step_mark = afsk_phase_step(cfg->mark_hz, cfg->fs);
    m->step_space = afsk_phase_step(cfg->space_hz, cfg->fs);
    m->step_bit = afsk_phase_step(cfg->baud, cfg->fs);
    m->amp_mark = cfg->amplitude;
    m->amp_space = cfg->amplitude * cfg->space_gain;
}

void afsk_mod_start(afsk_mod_t *m, const uint8_t *bits, size_t nbits)
{
    m->bits = bits;
    m->nbits = nbits;
    m->idx = 0;
    m->space = false;
    m->need_bit = true;
    m->active = nbits > 0;
    /* Half-step offset rounds the bit boundary to the nearest sample, so a whole
     * number of bit periods ends on an exact sample count. Phase is left as is. */
    m->bit_acc = m->step_bit / 2u;
}

void afsk_mod_continue(afsk_mod_t *m, const uint8_t *bits, size_t nbits)
{
    m->bits = bits;
    m->nbits = nbits;
    m->idx = 0;
    m->need_bit = true;
    m->active = nbits > 0;
}

size_t afsk_mod_fill(afsk_mod_t *m, int16_t *out, size_t n)
{
    if (!m->active) {
        return 0u;
    }
    uint32_t phase = m->phase;
    uint32_t bit_acc = m->bit_acc;
    const uint32_t step_bit = m->step_bit;
    bool space = m->space;
    uint32_t step = space ? m->step_space : m->step_mark;
    float amp = space ? m->amp_space : m->amp_mark;

    size_t k = 0;
    while (k < n) {
        if (m->need_bit) {
            if (m->idx >= m->nbits) {
                m->active = false;
                break;
            }
            if (((m->bits[m->idx >> 3] >> (m->idx & 7u)) & 1u) == 0u) {
                space = !space;
                step = space ? m->step_space : m->step_mark;
                amp = space ? m->amp_space : m->amp_mark;
            }
            m->need_bit = false;
        }
        float v = afsk_sin(phase) * amp;
        out[k++] = (int16_t)(v >= 0.0f ? v + 0.5f : v - 0.5f);
        phase += step;
        uint32_t prev = bit_acc;
        bit_acc += step_bit;
        if (bit_acc < prev) {
            m->idx++;
            m->need_bit = true;
        }
    }
    m->phase = phase;
    m->bit_acc = bit_acc;
    m->space = space;
    if (m->active && m->need_bit && m->idx >= m->nbits) {
        m->active = false;
    }
    return k;
}

bool afsk_mod_busy(const afsk_mod_t *m) { return m->active; }
