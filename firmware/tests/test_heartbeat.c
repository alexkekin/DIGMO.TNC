/* PC unit tests for app/ui/heartbeat. */
#include "heartbeat.h"

#include <stdio.h>
#include <stdlib.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

int main(void)
{
    CHECK(heartbeat_led(0, false));
    CHECK(heartbeat_led(99, false));
    CHECK(!heartbeat_led(100, false));
    CHECK(!heartbeat_led(999, false));
    CHECK(heartbeat_led(1000, false));
    CHECK(!heartbeat_led(4294967295u, false)); /* 4294967295 % 1000 = 295 */
    CHECK(heartbeat_led(500, true));

    /* Meter mode: 5 Hz (period 200 ms), 50 ms ON / 150 ms OFF. */
    CHECK(heartbeat_led_mode(0, HEARTBEAT_METER));
    CHECK(heartbeat_led_mode(40, HEARTBEAT_METER));
    CHECK(heartbeat_led_mode(49, HEARTBEAT_METER));
    CHECK(!heartbeat_led_mode(50, HEARTBEAT_METER));
    CHECK(!heartbeat_led_mode(199, HEARTBEAT_METER));
    CHECK(heartbeat_led_mode(200, HEARTBEAT_METER));
    CHECK(heartbeat_led_mode(249, HEARTBEAT_METER));
    CHECK(!heartbeat_led_mode(250, HEARTBEAT_METER));
    CHECK(!heartbeat_led_mode(399, HEARTBEAT_METER));
    CHECK(heartbeat_led_mode(500, HEARTBEAT_SAFE));
    CHECK(!heartbeat_led_mode(500, HEARTBEAT_NORMAL));
    if (g_failures) {
        printf("test_heartbeat: %d failure(s)\n", g_failures);
        return EXIT_FAILURE;
    }
    printf("test_heartbeat: all passed\n");
    return EXIT_SUCCESS;
}
