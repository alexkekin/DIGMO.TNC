/*
 * Audio streaming (HAL): TIM6 TRGO at 48 kHz drives the active ADC (ADC1 on PA0/VOPAMP1 for
 * 1200/300/loopback, or ADC2 on internal VOPAMP3 for 9600) and DAC3 channel 1 (internal only,
 * into the OPAMP1 follower whose output is PA2) through circular DMA, two 48-sample halves each
 * (1 ms per half). The ADC DMA half/complete interrupts notify one task; the DAC plays what the
 * modem task writes into the half the DMA is not reading.
 */
#ifndef AUDIO_IO_H
#define AUDIO_IO_H

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#define AUDIO_BLOCK 48u /* samples per half buffer = 1 ms at 48 kHz */

typedef enum {
    AUDIO_RX_1200_300 = 0, /* PA0 (ADC1_IN1) via OPAMP2 inverting PGA (-1..-31) */
    AUDIO_RX_9600 = 1,     /* PA1 (OPAMP3 VINP2, PB2=V_BIAS) -> internal ADC2_IN18 (+1..+16) */
    AUDIO_RX_LOOPBACK = 2  /* Internal OPAMP1 -> ADC1_IN13 (VOPAMP1), PA2 disconnected */
} audio_rx_source_t;

/* Calibrate and start OPAMP2, OPAMP1, OPAMP3 (internal output, factory trim), calibrate ADC1 and
 * ADC2, start DAC3 DMA and the active ADC DMA for `initial_src`, then TIM6. Each completed ADC
 * half sends one task notification to `notify`. Calls Error_Handler() on any HAL failure. */
void audio_io_start(TaskHandle_t notify, audio_rx_source_t initial_src);

/* Number of ADC halves completed so far (wraps). Read it once per wake-up and derive the block
 * from it, so the counter and the block always match even if another half completes meanwhile. */
uint32_t audio_io_block_seq(void);

/* The half that completed as block number `seq` (valid for ~1 ms after it completed). */
const uint16_t *audio_io_block(uint32_t seq);

/* The DAC half to fill after ADC block `seq`: the one with the same parity, which the DAC DMA
 * has just finished reading (both streams start on the same TRGO edge). 12-bit right-aligned. */
uint16_t *audio_io_dac_half(uint32_t seq);

/* DAC DMA underruns so far (the DMA missed a DAC request; the DAC stops until recovered). */
uint32_t audio_io_dac_underruns(void);

/* Modem task, once per block: after an underrun, restart the DAC DMA aligned with the ADC
 * (only when seq is even, i.e. the ADC is now writing the first half). Both DAC halves are
 * reset to mid-scale. */
void audio_io_dac_recover(uint32_t seq);

/* PGA gain step 0..4 (clamped to 4):
 * - OPAMP2 (1200/300): inverting PGA -1, -3, -7, -15, -31.
 * - OPAMP3 (9600):     step 0 = Follower (+1), steps 1..4 = non-inverting PGA +2, +4, +8, +16.
 * Takes effect at once; the next few samples may carry the switching transient. */
void audio_io_set_pga(uint8_t step);

/* Switch RX source (PA0 / OPAMP3->ADC2 / internal VOPAMP1 loopback).
 * Modem task only, at the start of an on-time even block (n == 1 && (seq & 1) == 0) when
 * switching between ADC1 and ADC2 so the DMA half parity stays aligned with DAC3. */
void audio_io_set_rx_source(audio_rx_source_t src);

#endif /* AUDIO_IO_H */
