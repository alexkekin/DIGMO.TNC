#include "bm78_ctrl.h"

#define BM78_ACTIVITY_HOLD_MS 100u
#define BM78_BRIDGE_PERIOD_MS 200u
#define BM78_BRIDGE_ON_MS     100u
#define BM78_ACT_PERIOD_MS    100u
#define BM78_ACT_ON_MS         50u
#define BM78_STANDBY_PERIOD_MS 2000u
#define BM78_STANDBY_ON_MS      200u

bm78_pins_t bm78_mode_pins(bm78_mode_t mode)
{
    bm78_pins_t p = { false, false, false, false, false, true, false };
    switch (mode) {
    case BM78_MODE_APP:
        p.sw_btn = true;
        p.rst_n = true;
        p.p2_0 = true;
        p.p2_4 = true;
        p.ean = false;
        p.strap_hiz = false;
        p.hw_flow = true;
        break;
    case BM78_MODE_EEPROM:
        p.sw_btn = true;
        p.rst_n = true;
        p.p2_0 = false;
        p.p2_4 = true;
        p.ean = false;
        p.strap_hiz = false;
        p.hw_flow = false;
        break;
    case BM78_MODE_FLASH:
        p.sw_btn = true;
        p.rst_n = true;
        p.p2_0 = false;
        p.p2_4 = false;
        p.ean = true;
        p.strap_hiz = false;
        p.hw_flow = false;
        break;
    case BM78_MODE_OFF:
    default:
        break;
    }
    return p;
}

bool bm78_bridge_mode_valid(uint8_t mode)
{
    return mode == (uint8_t)BM78_MODE_APP ||
           mode == (uint8_t)BM78_MODE_EEPROM ||
           mode == (uint8_t)BM78_MODE_FLASH;
}

bool bm78_led_on(bool present, bm78_mode_t mode, bool connected,
                 uint32_t now_ms, uint32_t last_activity_ms, bool has_activity)
{
    if (!present || mode == BM78_MODE_OFF) {
        return false;
    }
    if (mode == BM78_MODE_EEPROM || mode == BM78_MODE_FLASH) {
        return (now_ms % BM78_BRIDGE_PERIOD_MS) < BM78_BRIDGE_ON_MS;
    }
    if (has_activity && (uint32_t)(now_ms - last_activity_ms) < BM78_ACTIVITY_HOLD_MS) {
        return (now_ms % BM78_ACT_PERIOD_MS) < BM78_ACT_ON_MS;
    }
    if (connected) {
        return true;
    }
    return (now_ms % BM78_STANDBY_PERIOD_MS) < BM78_STANDBY_ON_MS;
}
