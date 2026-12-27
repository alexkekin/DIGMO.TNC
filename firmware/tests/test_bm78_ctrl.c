#include <assert.h>
#include <stdio.h>

#include "bm78_ctrl.h"

static void test_mode_pins(void)
{
    bm78_pins_t off = bm78_mode_pins(BM78_MODE_OFF);
    assert(!off.sw_btn && !off.rst_n && !off.ean && off.strap_hiz && !off.hw_flow);

    bm78_pins_t app = bm78_mode_pins(BM78_MODE_APP);
    assert(app.sw_btn && app.rst_n && app.p2_0 && app.p2_4 && !app.ean && !app.strap_hiz && app.hw_flow);

    bm78_pins_t eep = bm78_mode_pins(BM78_MODE_EEPROM);
    assert(eep.sw_btn && eep.rst_n && !eep.p2_0 && eep.p2_4 && !eep.ean && !eep.strap_hiz && !eep.hw_flow);

    bm78_pins_t fl = bm78_mode_pins(BM78_MODE_FLASH);
    assert(fl.sw_btn && fl.rst_n && !fl.p2_0 && !fl.p2_4 && fl.ean && !fl.strap_hiz && !fl.hw_flow);

    bm78_pins_t bad = bm78_mode_pins((bm78_mode_t)99);
    assert(!bad.sw_btn && bad.strap_hiz && !bad.hw_flow);
}

static void test_bridge_mode_valid(void)
{
    assert(!bm78_bridge_mode_valid(0));
    assert(bm78_bridge_mode_valid(1));
    assert(bm78_bridge_mode_valid(2));
    assert(bm78_bridge_mode_valid(3));
    assert(!bm78_bridge_mode_valid(4));
}

static void test_led_patterns(void)
{
    /* Absent or OFF: always false */
    assert(!bm78_led_on(false, BM78_MODE_APP, true, 0, 0, false));
    assert(!bm78_led_on(true, BM78_MODE_OFF, true, 0, 0, false));

    /* Bridge modes (EEPROM/FLASH): 100 ms ON / 100 ms OFF */
    assert(bm78_led_on(true, BM78_MODE_EEPROM, false, 0, 0, false));
    assert(!bm78_led_on(true, BM78_MODE_EEPROM, false, 100, 0, false));
    assert(bm78_led_on(true, BM78_MODE_FLASH, false, 250, 0, false));
    assert(!bm78_led_on(true, BM78_MODE_FLASH, false, 350, 0, false));

    /* Standby: 200 ms ON / 1800 ms OFF */
    assert(bm78_led_on(true, BM78_MODE_APP, false, 0, 0, false));
    assert(bm78_led_on(true, BM78_MODE_APP, false, 199, 0, false));
    assert(!bm78_led_on(true, BM78_MODE_APP, false, 200, 0, false));
    assert(!bm78_led_on(true, BM78_MODE_APP, false, 1999, 0, false));
    assert(bm78_led_on(true, BM78_MODE_APP, false, 2000, 0, false));

    /* Connected without recent activity: solid ON */
    assert(bm78_led_on(true, BM78_MODE_APP, true, 500, 0, false));
    assert(bm78_led_on(true, BM78_MODE_APP, true, 1500, 0, false));

    /* Connected with activity within 100 ms: fast 50 ms blink */
    assert(bm78_led_on(true, BM78_MODE_APP, true, 1010, 1000, true));
    assert(!bm78_led_on(true, BM78_MODE_APP, true, 1060, 1000, true));
    /* Activity expired after 100 ms: back to solid ON */
    assert(bm78_led_on(true, BM78_MODE_APP, true, 1100, 1000, true));
}

int main(void)
{
    test_mode_pins();
    test_bridge_mode_valid();
    test_led_patterns();
    printf("test_bm78_ctrl: OK\n");
    return 0;
}
