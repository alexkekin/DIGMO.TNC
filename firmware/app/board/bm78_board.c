#include "bm78_board.h"

#include "main.h"
#include "uart_bt.h"

#define BT_SW_BTN_PORT GPIOA
#define BT_SW_BTN_PIN  GPIO_PIN_9
#define BT_RST_N_PORT  GPIOA
#define BT_RST_N_PIN   GPIO_PIN_10
#define BT_P2_4_PORT   GPIOA
#define BT_P2_4_PIN    GPIO_PIN_15
#define BT_P2_0_PORT   GPIOB
#define BT_P2_0_PIN    GPIO_PIN_12
#define BT_EAN_PORT    GPIOB
#define BT_EAN_PIN     GPIO_PIN_3
#define BT_STATUS_PORT GPIOB
#define BT_STATUS_PIN  GPIO_PIN_4
#define BT_TXD_PORT    GPIOB
#define BT_TXD_PIN     GPIO_PIN_11
#define LED_BT_PORT    GPIOB
#define LED_BT_PIN     GPIO_PIN_15

static void pin_out_pp(GPIO_TypeDef *port, uint32_t pin, bool high)
{
    HAL_GPIO_WritePin(port, pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    GPIO_InitTypeDef g = { 0 };
    g.Pin = pin;
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(port, &g);
}

static void pin_analog(GPIO_TypeDef *port, uint32_t pin)
{
    GPIO_InitTypeDef g = { 0 };
    g.Pin = pin;
    g.Mode = GPIO_MODE_ANALOG;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(port, &g);
}

static void pin_input_pd(GPIO_TypeDef *port, uint32_t pin)
{
    GPIO_InitTypeDef g = { 0 };
    g.Pin = pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_PULLDOWN;
    HAL_GPIO_Init(port, &g);
}

static void pin_input_nopull(GPIO_TypeDef *port, uint32_t pin)
{
    GPIO_InitTypeDef g = { 0 };
    g.Pin = pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(port, &g);
}

static void apply_off(void)
{
    uart_bt_deinit();
    pin_out_pp(BT_SW_BTN_PORT, BT_SW_BTN_PIN, false);
    pin_out_pp(BT_RST_N_PORT, BT_RST_N_PIN, false);
    pin_out_pp(BT_EAN_PORT, BT_EAN_PIN, false);
    pin_analog(BT_P2_0_PORT, BT_P2_0_PIN);
    pin_analog(BT_P2_4_PORT, BT_P2_4_PIN);
    pin_analog(BT_STATUS_PORT, BT_STATUS_PIN);
}

bool bm78_board_probe(void)
{
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();

    /* Step 1: hold BM78 in reset/sleep and sample PB11 with internal pull-down. */
    uart_bt_deinit();
    pin_input_pd(BT_TXD_PORT, BT_TXD_PIN);
    pin_out_pp(BT_SW_BTN_PORT, BT_SW_BTN_PIN, false);
    pin_out_pp(BT_RST_N_PORT, BT_RST_N_PIN, false);
    pin_out_pp(BT_EAN_PORT, BT_EAN_PIN, false);
    pin_analog(BT_P2_0_PORT, BT_P2_0_PIN);
    pin_analog(BT_P2_4_PORT, BT_P2_4_PIN);
    HAL_Delay(5u);

    if (HAL_GPIO_ReadPin(BT_TXD_PORT, BT_TXD_PIN) != GPIO_PIN_RESET) {
        apply_off();
        return false;
    }

    /* Step 2: boot BM78 in Application Mode and wait for HCI_TXD idle HIGH. */
    pin_out_pp(BT_P2_0_PORT, BT_P2_0_PIN, true);
    pin_out_pp(BT_P2_4_PORT, BT_P2_4_PIN, true);
    pin_out_pp(BT_EAN_PORT, BT_EAN_PIN, false);
    pin_out_pp(BT_SW_BTN_PORT, BT_SW_BTN_PIN, true);
    HAL_Delay(5u);
    pin_out_pp(BT_RST_N_PORT, BT_RST_N_PIN, true);
    HAL_Delay(250u);

    bool present = (HAL_GPIO_ReadPin(BT_TXD_PORT, BT_TXD_PIN) == GPIO_PIN_SET);
    if (!present) {
        apply_off();
        return false;
    }

    pin_input_nopull(BT_STATUS_PORT, BT_STATUS_PIN);
    return true;
}

void bm78_board_set_mode(bm78_mode_t mode, void *notify_task)
{
    bm78_pins_t p = bm78_mode_pins(mode);
    if (mode == BM78_MODE_OFF || p.strap_hiz) {
        apply_off();
        return;
    }

    pin_input_nopull(BT_STATUS_PORT, BT_STATUS_PIN);
    /* Hold reset LOW while setting strap pins. */
    pin_out_pp(BT_RST_N_PORT, BT_RST_N_PIN, false);
    pin_out_pp(BT_P2_0_PORT, BT_P2_0_PIN, p.p2_0);
    pin_out_pp(BT_P2_4_PORT, BT_P2_4_PIN, p.p2_4);
    pin_out_pp(BT_EAN_PORT, BT_EAN_PIN, p.ean);
    pin_out_pp(BT_SW_BTN_PORT, BT_SW_BTN_PIN, p.sw_btn);
    HAL_Delay(10u);
    pin_out_pp(BT_RST_N_PORT, BT_RST_N_PIN, p.rst_n);
    HAL_Delay(50u);

    uart_bt_init(notify_task, p.hw_flow);
}

bool bm78_board_status_connected(void)
{
    /* PB4 <- BM78 P1_5 (STATUS2_IND): LOW = Connected, HIGH = Standby */
    return HAL_GPIO_ReadPin(BT_STATUS_PORT, BT_STATUS_PIN) == GPIO_PIN_RESET;
}

void bm78_board_led_init(bool enable_pin)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    if (!enable_pin) {
        pin_analog(LED_BT_PORT, LED_BT_PIN);
        return;
    }
    /* FT_f Open-Drain, NoPull: HIGH (Hi-Z) = LED OFF, LOW = LED ON */
    HAL_GPIO_WritePin(LED_BT_PORT, LED_BT_PIN, GPIO_PIN_SET);
    GPIO_InitTypeDef g = { 0 };
    g.Pin = LED_BT_PIN;
    g.Mode = GPIO_MODE_OUTPUT_OD;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(LED_BT_PORT, &g);
}

void bm78_board_led_set(bool on)
{
    HAL_GPIO_WritePin(LED_BT_PORT, LED_BT_PIN, on ? GPIO_PIN_RESET : GPIO_PIN_SET);
}
