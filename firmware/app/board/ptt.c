#include "ptt.h"

#include "indicator.h"
#include "main.h"

static uint8_t selected; /* 0 simplex, 1 multiplex */
static bool keyed;

static void release_both(void)
{
    HAL_GPIO_WritePin(PTT_SIMPLEX_GPIO_Port, PTT_SIMPLEX_Pin, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(PTT_MULTIPLEX_GPIO_Port, PTT_MULTIPLEX_Pin, GPIO_PIN_RESET);
}

void ptt_init(void)
{
    selected = 0u;
    ptt_set(false);
}

void ptt_select(uint8_t channel)
{
    selected = channel != 0u ? 1u : 0u;
    if (!keyed) {
        release_both();
    }
}

void ptt_set(bool on)
{
    if (!on) {
        release_both();
    } else if (!keyed) {
        /* The channel is latched here: a later ptt_select() waits for the next key-up. The
         * other pin is driven low first, so both are never high together. */
        release_both();
        if (selected != 0u) {
            HAL_GPIO_WritePin(PTT_MULTIPLEX_GPIO_Port, PTT_MULTIPLEX_Pin, GPIO_PIN_SET);
        } else {
            HAL_GPIO_WritePin(PTT_SIMPLEX_GPIO_Port, PTT_SIMPLEX_Pin, GPIO_PIN_SET);
        }
    }
    keyed = on;
    ind_ptt(on);
}
