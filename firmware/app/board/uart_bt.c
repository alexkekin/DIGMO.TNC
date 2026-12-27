#include "uart_bt.h"

#include <string.h>

#include "FreeRTOS.h"
#include "main.h"
#include "task.h"

#define RX_BUF_SIZE 512u
#define TX_BUF_SIZE 768u /* fits one max 679-byte KISS frame */

static uint8_t rx_buf[RX_BUF_SIZE];
static volatile uint16_t rx_head;
static volatile uint16_t rx_tail;

static uint8_t tx_buf[TX_BUF_SIZE];
static volatile uint16_t tx_len;
static volatile uint16_t tx_pos;
static volatile bool tx_active;
static volatile uint32_t tx_done_cnt;

static volatile uint32_t rx_bytes_cnt;
static volatile uint32_t rx_drop_cnt;
static volatile uint32_t err_cnt;

static TaskHandle_t g_notify_task;
static bool g_inited;

static void gpio_set_af7(GPIO_TypeDef *port, uint32_t pin_mask)
{
    GPIO_InitTypeDef g = { 0 };
    g.Pin = pin_mask;
    g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = GPIO_AF7_USART3;
    HAL_GPIO_Init(port, &g);
}

static void gpio_set_analog(GPIO_TypeDef *port, uint32_t pin_mask)
{
    GPIO_InitTypeDef g = { 0 };
    g.Pin = pin_mask;
    g.Mode = GPIO_MODE_ANALOG;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(port, &g);
}

static void configure_usart3(bool hw_flow)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq();
    USART3->CR1 = 0u;
    USART3->CR2 = 0u;
    USART3->CR3 = hw_flow ? (USART_CR3_RTSE | USART_CR3_CTSE) : 0u;
    USART3->BRR = (pclk1 + (UART_BT_BAUD / 2u)) / UART_BT_BAUD;
    USART3->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF |
                  USART_ICR_TCCF;
    USART3->CR1 = USART_CR1_TE | USART_CR1_RE | USART_CR1_RXNEIE_RXFNEIE | USART_CR1_UE;
}

void uart_bt_init(void *notify_task, bool hw_flow)
{
    g_notify_task = (TaskHandle_t)notify_task;
    rx_head = 0u;
    rx_tail = 0u;
    tx_len = 0u;
    tx_pos = 0u;
    tx_active = false;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_USART3_CLK_ENABLE();

    gpio_set_af7(GPIOB, GPIO_PIN_10 | GPIO_PIN_11);
    if (hw_flow) {
        gpio_set_af7(GPIOB, GPIO_PIN_13 | GPIO_PIN_14);
    } else {
        gpio_set_analog(GPIOB, GPIO_PIN_13 | GPIO_PIN_14);
    }

    configure_usart3(hw_flow);

    HAL_NVIC_SetPriority(USART3_IRQn, 6, 0);
    HAL_NVIC_EnableIRQ(USART3_IRQn);
    g_inited = true;
}

void uart_bt_deinit(void)
{
    g_inited = false;
    HAL_NVIC_DisableIRQ(USART3_IRQn);
    USART3->CR1 = 0u;
    USART3->CR3 = 0u;
    __HAL_RCC_USART3_CLK_DISABLE();
    tx_active = false;
    tx_len = 0u;
    tx_pos = 0u;
    rx_head = 0u;
    rx_tail = 0u;
    gpio_set_analog(GPIOB, GPIO_PIN_10 | GPIO_PIN_11 | GPIO_PIN_13 | GPIO_PIN_14);
}

void uart_bt_set_flow_control(bool hw_flow)
{
    if (!g_inited) {
        return;
    }
    HAL_NVIC_DisableIRQ(USART3_IRQn);
    uint32_t cr1 = USART3->CR1;
    USART3->CR1 = 0u;
    if (hw_flow) {
        gpio_set_af7(GPIOB, GPIO_PIN_13 | GPIO_PIN_14);
        USART3->CR3 = USART_CR3_RTSE | USART_CR3_CTSE;
    } else {
        USART3->CR3 = 0u;
        gpio_set_analog(GPIOB, GPIO_PIN_13 | GPIO_PIN_14);
    }
    USART3->CR1 = cr1;
    HAL_NVIC_EnableIRQ(USART3_IRQn);
}

size_t uart_bt_read(uint8_t *out, size_t max_len)
{
    if (!g_inited || max_len == 0u) {
        return 0u;
    }
    size_t n = 0u;
    uint16_t tail = rx_tail;
    uint16_t head = rx_head;
    while (n < max_len && tail != head) {
        out[n++] = rx_buf[tail];
        tail = (uint16_t)((tail + 1u) % RX_BUF_SIZE);
    }
    rx_tail = tail;
    return n;
}

bool uart_bt_write(const uint8_t *data, size_t len)
{
    if (!g_inited || len == 0u || len > TX_BUF_SIZE) {
        return false;
    }
    if (tx_active) {
        return false;
    }
    memcpy(tx_buf, data, len);
    tx_len = (uint16_t)len;
    tx_pos = 0u;
    tx_active = true;
    USART3->CR1 |= USART_CR1_TXEIE_TXFNFIE;
    return true;
}

bool uart_bt_tx_busy(void)
{
    return tx_active;
}

uint32_t uart_bt_tx_complete_count(void)
{
    return tx_done_cnt;
}

void uart_bt_rx_flush(void)
{
    if (!g_inited) {
        return;
    }
    HAL_NVIC_DisableIRQ(USART3_IRQn);
    rx_head = 0u;
    rx_tail = 0u;
    HAL_NVIC_EnableIRQ(USART3_IRQn);
}

uint32_t uart_bt_rx_bytes(void)
{
    return rx_bytes_cnt;
}

uint32_t uart_bt_rx_dropped(void)
{
    return rx_drop_cnt;
}

uint32_t uart_bt_errors(void)
{
    return err_cnt;
}

void USART3_IRQHandler(void)
{
    uint32_t isr = USART3->ISR;
    bool wake = false;

    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0u) {
        USART3->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
        err_cnt++;
    }

    if ((isr & USART_ISR_RXNE_RXFNE) != 0u) {
        uint8_t b = (uint8_t)(USART3->RDR & 0xFFu);
        rx_bytes_cnt++;
        uint16_t next = (uint16_t)((rx_head + 1u) % RX_BUF_SIZE);
        if (next != rx_tail) {
            rx_buf[rx_head] = b;
            rx_head = next;
        } else {
            rx_drop_cnt++;
        }
        wake = true;
    }

    if (tx_active && (USART3->CR1 & USART_CR1_TXEIE_TXFNFIE) != 0u &&
        (isr & USART_ISR_TXE_TXFNF) != 0u) {
        if (tx_pos < tx_len) {
            USART3->TDR = tx_buf[tx_pos++];
        }
        if (tx_pos >= tx_len) {
            USART3->CR1 &= ~USART_CR1_TXEIE_TXFNFIE;
            USART3->CR1 |= USART_CR1_TCIE;
        }
    }

    if (tx_active && (USART3->CR1 & USART_CR1_TCIE) != 0u && (isr & USART_ISR_TC) != 0u) {
        USART3->CR1 &= ~USART_CR1_TCIE;
        USART3->ICR = USART_ICR_TCCF;
        tx_active = false;
        tx_done_cnt++;
        wake = true;
    }

    if (wake && g_notify_task != NULL) {
        BaseType_t woken = pdFALSE;
        vTaskNotifyGiveFromISR(g_notify_task, &woken);
        portYIELD_FROM_ISR(woken);
    }
}
