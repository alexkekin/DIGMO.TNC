/* PTT outputs: PB0 PTT_SIMPLEX (Q1 pulls the radio's PTT line to GND) and PB1 PTT_MULTIPLEX
 * (Q2 loads the microphone line). Only the selected channel is ever keyed; the other pin stays
 * low. The TX LED is switched together with PTT. */
#ifndef PTT_H
#define PTT_H

#include <stdbool.h>
#include <stdint.h>

/* PTT released (both pins low), simplex selected, TX LED off. Call after MX_GPIO_Init() and
 * led_init(). */
void ptt_init(void);

/* Select the channel to key: 0 = simplex (PB0), any other value = multiplex (PB1). While PTT is
 * released it applies at once; while keyed it is pending and applies at the next off -> on.
 * Task context only (the same task as ptt_set). */
void ptt_select(uint8_t channel);

/* Key (true) or release (false) the transmitter; the TX LED follows. Keying drives only the
 * selected channel's pin; releasing drives both low. Task context only. */
void ptt_set(bool on);

#endif /* PTT_H */
