/*
 * Deferred-init USART3 driver for BM78SPPS5MC2 Bluetooth (PB10 TX, PB11 RX, PB13 CTS, PB14 RTS).
 *
 * Driven directly via CMSIS registers (no HAL_UART_MODULE_ENABLED needed) with interrupt-driven
 * ring buffers at NVIC priority 6 (same as USB_LP, never blocking audio DMA1 CH1/CH2).
 * Pins remain untouched until uart_bt_init() is called after BM78 auto-detection succeeds.
 */
#ifndef UART_BT_H
#define UART_BT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UART_BT_BAUD 115200u

/* Configure GPIOs (AF7) and USART3 at 115200 8N1. notify_task is woken on RX bytes / TX complete. */
void uart_bt_init(void *notify_task, bool hw_flow);

/* Deinitialize USART3 and return PB10, PB11, PB13, PB14 to Analog Hi-Z (prevents back-feeding). */
void uart_bt_deinit(void);

/* Enable or disable hardware RTS/CTS flow control dynamically (true for APP, false for EEPROM/FLASH). */
void uart_bt_set_flow_control(bool hw_flow);

/* Non-blocking read from RX ring buffer; returns bytes copied. */
size_t uart_bt_read(uint8_t *out, size_t max_len);

/* Non-blocking write to TX buffer; false if a transfer is already in flight or buffer too small. */
bool uart_bt_write(const uint8_t *data, size_t len);

/* True while TX data is still being shifted out. */
bool uart_bt_tx_busy(void);

/* Monotonic counter incremented when a TX transfer finishes (TC/TX buffer empty). */
uint32_t uart_bt_tx_complete_count(void);

/* Clear RX ring buffer (e.g. when entering bridge mode or resetting BM78). */
void uart_bt_rx_flush(void);

/* Total received bytes and USART3 error count (ORE/FE/NE). */
uint32_t uart_bt_rx_bytes(void);
uint32_t uart_bt_rx_dropped(void);
uint32_t uart_bt_errors(void);

#endif /* UART_BT_H */
