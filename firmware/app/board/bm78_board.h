/*
 * Board-level GPIO driver for BM78SPPS5MC2 Bluetooth module and LED5 (BT, PB15 open-drain).
 *
 * Pin mapping (rev 3.0 hardware):
 *   PA9  -> BT_SW_BTN (U3.5,  R23 22k pull-down)
 *   PA10 -> BT_RST_N  (U3.21, active-low reset)
 *   PB12 -> BT_P2_0   (U3.18)
 *   PA15 -> BT_P2_4   (U3.19)
 *   PB3  -> BT_EAN    (U3.20, R21 4.7k pull-down)
 *   PB4  <- BT_STATUS (U3.12 P1_5: LOW = Connected, HIGH = Standby)
 *   PB11 <- BT_TXD    (U3.23 HCI_TXD: sampled with PULLDOWN during boot auto-detect)
 *   PB15 -> LED_BT    (LED5 blue cathode, +5V -> R22 470R -> LED5 -> PB15 FT_f Open-Drain)
 */
#ifndef BM78_BOARD_H
#define BM78_BOARD_H

#include <stdbool.h>

#include "bm78_ctrl.h"

/* Probe BM78 presence on PB11 (100% safe on rev 2.0 boards without BM78).
 * Leaves BM78 in APP mode if present (caller switches to OFF if bt_enable == 0),
 * or strictly OFF with Analog Hi-Z pins if absent. */
bool bm78_board_probe(void);

/* Apply target operating mode (strap pins, reset pulse, USART3 flow control). */
void bm78_board_set_mode(bm78_mode_t mode, void *notify_task);

/* Read PB4 (BT_STATUS): true when SPP/BLE link is connected (pin LOW). */
bool bm78_board_status_connected(void);

/* Configure/drive blue LED5 (PB15 FT_f Open-Drain). enable_pin=false leaves PB15 Analog Hi-Z. */
void bm78_board_led_init(bool enable_pin);
void bm78_board_led_set(bool on);

#endif /* BM78_BOARD_H */
