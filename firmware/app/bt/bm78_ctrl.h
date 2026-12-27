/*
 * BM78SPPS5MC2 Bluetooth module control logic (HAL-free, RTOS-free).
 *
 * Defines operating modes, GPIO strap truth table (per Microchip DS60001380),
 * and LED5 (BT) blink pattern calculation.
 */
#ifndef BM78_CTRL_H
#define BM78_CTRL_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    BM78_MODE_OFF    = 0, /* SW_BTN=L, RST_N=L, EAN=L, P2_0/P2_4/USART3 Hi-Z */
    BM78_MODE_APP    = 1, /* SW_BTN=H, P2_0=H, P2_4=H, EAN=L, pulse RST_N */
    BM78_MODE_EEPROM = 2, /* SW_BTN=H, P2_0=L, P2_4=H, EAN=L, pulse RST_N (UI Tool) */
    BM78_MODE_FLASH  = 3  /* SW_BTN=H, P2_0=L, P2_4=L, EAN=H, pulse RST_N (isBTflash) */
} bm78_mode_t;

typedef struct {
    bool sw_btn;      /* PA9 -> U3.5  (SW_BTN) */
    bool rst_n;       /* PA10 -> U3.21 (~RST)  */
    bool p2_0;        /* PB12 -> U3.18 (P2_0)  */
    bool p2_4;        /* PA15 -> U3.19 (P2_4)  */
    bool ean;         /* PB3  -> U3.20 (EAN)   */
    bool strap_hiz;   /* true when P2_0, P2_4, and USART3 must be Analog Hi-Z */
    bool hw_flow;     /* true when USART3 RTS/CTS must be enabled */
} bm78_pins_t;

/* Compute strap pin levels and UART flow-control flag for a target mode.
 * Unknown modes fall back safely to BM78_MODE_OFF. */
bm78_pins_t bm78_mode_pins(bm78_mode_t mode);

/* True if mode is a valid bridge target (APP, EEPROM, or FLASH). */
bool bm78_bridge_mode_valid(uint8_t mode);

/* Returns true when LED5 (BT, active-low open-drain on PB15) should be ON.
 * - !present or mode == OFF: always OFF
 * - mode == EEPROM or FLASH: fast blink (100 ms ON / 100 ms OFF)
 * - mode == APP:
 *     activity within last 100 ms: fast toggle (50 ms ON / 50 ms OFF)
 *     connected: solid ON
 *     standby: slow blink (200 ms ON / 1800 ms OFF) */
bool bm78_led_on(bool present, bm78_mode_t mode, bool connected,
                 uint32_t now_ms, uint32_t last_activity_ms, bool has_activity);

#endif /* BM78_CTRL_H */
