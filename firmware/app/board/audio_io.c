#include "audio_io.h"

#include "adc.h"
#include "dac.h"
#include "diag_board.h"
#include "main.h"
#include "opamp.h"
#include "stm32g4xx_ll_adc.h"
#include "stm32g4xx_ll_opamp.h"
#include "tim.h"

#define DAC_MID 2048u

extern DMA_HandleTypeDef hdma_adc1; /* adc.c: shared via DMAMUX1 between ADC1 and ADC2 */

static OPAMP_HandleTypeDef hopamp3;
static ADC_HandleTypeDef hadc2;
static audio_rx_source_t cur_src = AUDIO_RX_1200_300;
static bool using_adc2;

static uint16_t adc_buf[2u * AUDIO_BLOCK];
static uint16_t dac_buf[2u * AUDIO_BLOCK];
static TaskHandle_t notify_task;
static volatile uint32_t block_seq; /* halves completed; odd = first half, even = second */
static volatile uint32_t dac_underruns;
static volatile bool dac_underrun; /* set in the DAC interrupt, cleared by audio_io_dac_recover */

static void dac_fill_mid(void)
{
    for (size_t i = 0; i < 2u * AUDIO_BLOCK; i++) {
        dac_buf[i] = DAC_MID;
    }
}

static HAL_StatusTypeDef dac_start(void)
{
    /* The output holds mid-scale until the first DMA transfer. */
    if (HAL_DAC_SetValue(&hdac3, DAC_CHANNEL_1, DAC_ALIGN_12B_R, DAC_MID) != HAL_OK) {
        return HAL_ERROR;
    }
    return HAL_DAC_Start_DMA(&hdac3, DAC_CHANNEL_1, (uint32_t *)dac_buf, 2u * AUDIO_BLOCK,
                             DAC_ALIGN_12B_R);
}

/* Initialize OPAMP3 for rev 2.0 9600 RX (PA1 = VINP2, PB2 = VINM0 = V_BIAS, internal output to
 * ADC2_IN18 so PB1 stays PTT_MULTIPLEX). Uses factory trim because HAL_OPAMP_SelfCalibrate
 * requires OPAMPINTEN == 0 (which would momentarily connect PB1). */
static void opamp3_init_and_start(void)
{
    GPIO_InitTypeDef gpio = { 0 };
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    gpio.Mode = GPIO_MODE_ANALOG;
    gpio.Pull = GPIO_NOPULL;
    gpio.Pin = GPIO_PIN_1; /* PA1: OPAMP3_VINP2 */
    HAL_GPIO_Init(GPIOA, &gpio);
    gpio.Pin = GPIO_PIN_2; /* PB2: OPAMP3_VINM0 (V_BIAS) */
    HAL_GPIO_Init(GPIOB, &gpio);

    hopamp3.Instance = OPAMP3;
    hopamp3.Init.PowerMode = OPAMP_POWERMODE_NORMALSPEED;
    hopamp3.Init.Mode = OPAMP_FOLLOWER_MODE;
    hopamp3.Init.NonInvertingInput = OPAMP_NONINVERTINGINPUT_IO2;
    hopamp3.Init.InternalOutput = ENABLE;
    hopamp3.Init.TimerControlledMuxmode = OPAMP_TIMERCONTROLLEDMUXMODE_DISABLE;
    hopamp3.Init.UserTrimming = OPAMP_TRIMMING_FACTORY;
    if (HAL_OPAMP_Init(&hopamp3) != HAL_OK || HAL_OPAMP_Start(&hopamp3) != HAL_OK) {
        Error_Handler();
    }
}

/* Initialize ADC2 identically to ADC1, sampling internal OPAMP3 output (ADC2_IN18). */
static void adc2_init_and_calibrate(void)
{
    ADC_ChannelConfTypeDef ch = { 0 };

    hadc2.Instance = ADC2;
    hadc2.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV4;
    hadc2.Init.Resolution = ADC_RESOLUTION_12B;
    hadc2.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc2.Init.GainCompensation = 0;
    hadc2.Init.ScanConvMode = ADC_SCAN_DISABLE;
    hadc2.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    hadc2.Init.LowPowerAutoWait = DISABLE;
    hadc2.Init.ContinuousConvMode = DISABLE;
    hadc2.Init.NbrOfConversion = 1;
    hadc2.Init.DiscontinuousConvMode = DISABLE;
    hadc2.Init.ExternalTrigConv = ADC_EXTERNALTRIG_T6_TRGO;
    hadc2.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_RISING;
    hadc2.Init.DMAContinuousRequests = ENABLE;
    hadc2.Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
    hadc2.Init.OversamplingMode = DISABLE;
    if (HAL_ADC_Init(&hadc2) != HAL_OK) {
        Error_Handler();
    }

    ch.Channel = ADC_CHANNEL_VOPAMP3_ADC2;
    ch.Rank = ADC_REGULAR_RANK_1;
    ch.SamplingTime = ADC_SAMPLETIME_47CYCLES_5;
    ch.SingleDiff = ADC_SINGLE_ENDED;
    ch.OffsetNumber = ADC_OFFSET_NONE;
    ch.Offset = 0;
    if (HAL_ADC_ConfigChannel(&hadc2, &ch) != HAL_OK) {
        Error_Handler();
    }
    if (HAL_ADCEx_Calibration_Start(&hadc2, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
}

static void bind_and_start_adc(bool adc2)
{
    ADC_HandleTypeDef *target = adc2 ? &hadc2 : &hadc1;
    hdma_adc1.Init.Request = adc2 ? DMA_REQUEST_ADC2 : DMA_REQUEST_ADC1;
    if (HAL_DMA_Init(&hdma_adc1) != HAL_OK) {
        Error_Handler();
    }
    __HAL_LINKDMA(target, DMA_Handle, hdma_adc1);
    using_adc2 = adc2;
    if (HAL_ADC_Start_DMA(target, (uint32_t *)adc_buf, 2u * AUDIO_BLOCK) != HAL_OK) {
        Error_Handler();
    }
}

void audio_io_start(TaskHandle_t notify, audio_rx_source_t initial_src)
{
    notify_task = notify;
    dac_fill_mid();

    if (HAL_OPAMP_SelfCalibrate(&hopamp2) != HAL_OK || HAL_OPAMP_Start(&hopamp2) != HAL_OK) {
        Error_Handler();
    }
    /* TX follower: DAC3 CH1 (internal) -> OPAMP1 -> PA2. Started before the DAC, like OPAMP2. */
    if (HAL_OPAMP_SelfCalibrate(&hopamp1) != HAL_OK || HAL_OPAMP_Start(&hopamp1) != HAL_OK) {
        Error_Handler();
    }
    opamp3_init_and_start();
    diag_board_stage(DIAG_STAGE_OPAMP);
    if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) {
        Error_Handler();
    }
    adc2_init_and_calibrate();
    diag_board_stage(DIAG_STAGE_ADC_CAL);
    if (dac_start() != HAL_OK) {
        Error_Handler();
    }

    cur_src = initial_src;
    if (initial_src == AUDIO_RX_9600) {
        bind_and_start_adc(true);
    } else {
        const bool lb = initial_src == AUDIO_RX_LOOPBACK;
        const uint32_t ch = lb ? LL_ADC_CHANNEL_VOPAMP1 : LL_ADC_CHANNEL_1;
        LL_ADC_SetChannelSamplingTime(ADC1, ch, LL_ADC_SAMPLINGTIME_47CYCLES_5);
        LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, ch);
        LL_OPAMP_SetInternalOutput(OPAMP1, lb ? LL_OPAMP_INTERNAL_OUTPUT_ENABLED
                                              : LL_OPAMP_INTERNAL_OUTPUT_DISABLED);
        using_adc2 = false;
        if (HAL_ADC_Start_DMA(&hadc1, (uint32_t *)adc_buf, 2u * AUDIO_BLOCK) != HAL_OK) {
            Error_Handler();
        }
    }
    /* Last: ADC and DAC start on the same TRGO edge. */
    if (HAL_TIM_Base_Start(&htim6) != HAL_OK) {
        Error_Handler();
    }
    diag_board_stage(DIAG_STAGE_AUDIO_START);
}

uint32_t audio_io_block_seq(void)
{
    return block_seq;
}

const uint16_t *audio_io_block(uint32_t seq)
{
    /* Halves complete strictly alternately, first half first: seq 1, 3, 5... is the first. */
    return (seq & 1u) ? &adc_buf[0] : &adc_buf[AUDIO_BLOCK];
}

uint16_t *audio_io_dac_half(uint32_t seq)
{
    return (seq & 1u) ? &dac_buf[0] : &dac_buf[AUDIO_BLOCK];
}

uint32_t audio_io_dac_underruns(void)
{
    return dac_underruns;
}

void audio_io_dac_recover(uint32_t seq)
{
    if (!dac_underrun || (seq & 1u) != 0u) {
        return;
    }
    /* The ADC is writing its first half now: a DAC restarted here reads index 0 in step. */
    (void)HAL_DAC_Stop_DMA(&hdac3, DAC_CHANNEL_1);
    dac_fill_mid();
    dac_underrun = false;
    if (dac_start() != HAL_OK) {
        Error_Handler();
    }
}

/* DAC3 underrun arrives on TIM6_DAC_IRQn (TIM6, DAC1 and DAC3 underrun), whose handler calls
 * HAL_DAC_IRQHandler(&hdac3). */
void HAL_DAC_DMAUnderrunCallbackCh1(DAC_HandleTypeDef *hdac)
{
    if (hdac != &hdac3) {
        return;
    }
    dac_underruns++;
    dac_underrun = true;
}

static void block_ready(ADC_HandleTypeDef *hadc)
{
    if ((hadc != &hadc1 && hadc != &hadc2) || notify_task == NULL) {
        return;
    }
    block_seq++;
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(notify_task, &woken);
    portYIELD_FROM_ISR(woken);
}

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef *hadc)
{
    block_ready(hadc);
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
    block_ready(hadc);
}

void audio_io_set_pga(uint8_t step)
{
    static const uint32_t gain2[] = {
        OPAMP_PGA_GAIN_2_OR_MINUS_1, OPAMP_PGA_GAIN_4_OR_MINUS_3, OPAMP_PGA_GAIN_8_OR_MINUS_7,
        OPAMP_PGA_GAIN_16_OR_MINUS_15, OPAMP_PGA_GAIN_32_OR_MINUS_31
    };
    /* OPAMP3 (9600 non-inverting): step 0 = Follower (+1), steps 1..4 = PGA +2, +4, +8, +16
     * with PB2 (VINM0) tied to V_BIAS. */
    static const uint32_t mode3[] = {
        LL_OPAMP_MODE_FOLLOWER,
        LL_OPAMP_MODE_PGA_IO0_BIAS | OPAMP_PGA_GAIN_2_OR_MINUS_1,
        LL_OPAMP_MODE_PGA_IO0_BIAS | OPAMP_PGA_GAIN_4_OR_MINUS_3,
        LL_OPAMP_MODE_PGA_IO0_BIAS | OPAMP_PGA_GAIN_8_OR_MINUS_7,
        LL_OPAMP_MODE_PGA_IO0_BIAS | OPAMP_PGA_GAIN_16_OR_MINUS_15
    };
    if (step >= sizeof gain2 / sizeof gain2[0]) {
        step = (uint8_t)(sizeof gain2 / sizeof gain2[0] - 1u);
    }
    LL_OPAMP_SetPGAGain(hopamp2.Instance, gain2[step]);
    MODIFY_REG(hopamp3.Instance->CSR, OPAMP_CSR_VMSEL | OPAMP_CSR_PGGAIN, mode3[step]);
}

void audio_io_set_rx_source(audio_rx_source_t src)
{
    if (src == cur_src) {
        return;
    }
    const bool want_adc2 = (src == AUDIO_RX_9600);
    const bool want_lb = (src == AUDIO_RX_LOOPBACK);

    if (!using_adc2 && !want_adc2) {
        /* Fast in-place ADC1 rank-1 channel switch (PA0 <-> VOPAMP1), DMA stays running. */
        const uint32_t channel = want_lb ? LL_ADC_CHANNEL_VOPAMP1 : LL_ADC_CHANNEL_1;
        taskENTER_CRITICAL();
        if (LL_ADC_REG_IsConversionOngoing(ADC1) != 0UL) {
            LL_ADC_REG_StopConversion(ADC1);
            for (uint32_t i = 0; i < 10000u && LL_ADC_REG_IsStopConversionOngoing(ADC1) != 0UL;
                 i++) {
            }
        }
        LL_ADC_SetChannelSamplingTime(ADC1, channel, LL_ADC_SAMPLINGTIME_47CYCLES_5);
        LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, channel);
        LL_OPAMP_SetInternalOutput(OPAMP1, want_lb ? LL_OPAMP_INTERNAL_OUTPUT_ENABLED
                                                   : LL_OPAMP_INTERNAL_OUTPUT_DISABLED);
        LL_ADC_REG_StartConversion(ADC1);
        cur_src = src;
        taskEXIT_CRITICAL();
        return;
    }

    /* Cross-ADC switch (ADC1 <-> ADC2) via DMAMUX1 on DMA1_Channel1. Called on an even block so
     * restarting DMA1_Channel1 from adc_buf[0] stays in lockstep with DAC3 reading dac_buf[0]. */
    ADC_HandleTypeDef *prev = using_adc2 ? &hadc2 : &hadc1;
    (void)HAL_ADC_Stop_DMA(prev);
    LL_OPAMP_SetInternalOutput(OPAMP1, want_lb ? LL_OPAMP_INTERNAL_OUTPUT_ENABLED
                                               : LL_OPAMP_INTERNAL_OUTPUT_DISABLED);
    if (!want_adc2) {
        const uint32_t channel = want_lb ? LL_ADC_CHANNEL_VOPAMP1 : LL_ADC_CHANNEL_1;
        LL_ADC_SetChannelSamplingTime(ADC1, channel, LL_ADC_SAMPLINGTIME_47CYCLES_5);
        LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, channel);
    }
    cur_src = src;
    bind_and_start_adc(want_adc2);
}
