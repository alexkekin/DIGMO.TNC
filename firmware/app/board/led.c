#include "led.h"

#include "indicator.h"
#include "main.h"

#include "FreeRTOS.h"
#include "task.h"

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
} led_pin_t;

/* Order matches ind_led_t; pins come from the CubeMX labels in main.h */
static const led_pin_t s_pins[IND_LED_COUNT] = {
    [IND_LED_TX]    = { LED_TX_GPIO_Port,    LED_TX_Pin },
    [IND_LED_DCD]   = { LED_DCD_GPIO_Port,   LED_DCD_Pin },
    [IND_LED_RX]    = { LED_RX_GPIO_Port,    LED_RX_Pin },
    [IND_LED_ERROR] = { LED_ERROR_GPIO_Port, LED_ERROR_Pin },
};

static void led_write(ind_led_t led, bool on)
{
    /* LEDs are driven high (anode via 470 R from the pin, cathode to GND) */
    HAL_GPIO_WritePin(s_pins[led].port, s_pins[led].pin, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

static uint32_t led_now_ms(void)
{
    return HAL_GetTick();  /* 1 ms, TIM7 time base */
}

static void led_lock(void)
{
    /* No-op before the scheduler runs (led_init is called from main). */
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        taskENTER_CRITICAL();
    }
}

static void led_unlock(void)
{
    if (xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        taskEXIT_CRITICAL();
    }
}

static const ind_port_t s_port = {
    .write = led_write,
    .now_ms = led_now_ms,
    .lock = led_lock,
    .unlock = led_unlock,
};

void led_init(void)
{
    ind_init(&s_port);
}
