#include "auto_gain.h"

static const uint8_t GAIN[AUTO_GAIN_STEPS] = { 1u, 3u, 7u, 15u, 31u };

static void measure(auto_gain_t *a)
{
    a->settling = false;
    a->left = AUTO_GAIN_MEASURE_BLOCKS;
    a->peak = 0;
    a->clipped = false;
}

void auto_gain_start(auto_gain_t *a, uint8_t step)
{
    a->step = step < AUTO_GAIN_STEPS ? step : AUTO_GAIN_STEPS - 1u;
    a->rounds = 0;
    a->silent = false;
    measure(a);
}

/* Highest step whose predicted peak stays below the target. */
static uint8_t best_step(uint8_t cur, uint16_t peak)
{
    uint8_t best = 0;
    for (uint8_t s = 0; s < AUTO_GAIN_STEPS; s++) {
        if ((uint32_t)peak * GAIN[s] < (uint32_t)AUTO_GAIN_TARGET * GAIN[cur]) {
            best = s;
        }
    }
    return best;
}

bool auto_gain_block(auto_gain_t *a, uint16_t peak, bool clipped, uint8_t *step)
{
    *step = a->step;
    if (a->settling) {
        if (--a->left == 0u) {
            measure(a);
        }
        return false;
    }
    if (peak > a->peak) {
        a->peak = peak;
    }
    a->clipped = a->clipped || clipped;
    if (--a->left > 0u) {
        return false;
    }
    a->rounds++;
    if (a->clipped && a->step > 0u && a->rounds < AUTO_GAIN_ROUNDS) {
        a->step--;
        *step = a->step;
        a->settling = true;
        a->left = AUTO_GAIN_SETTLE_BLOCKS;
        return false;
    }
    if (!a->clipped && a->peak >= AUTO_GAIN_SILENT) {
        a->step = best_step(a->step, a->peak);
    }
    a->silent = !a->clipped && a->peak < AUTO_GAIN_SILENT;
    *step = a->step;
    return true;
}
