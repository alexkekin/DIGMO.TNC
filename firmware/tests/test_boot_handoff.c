/* PC unit tests for app/boot/boot_handoff (RAM handoff and boot decision). */
#include "boot_handoff.h"

#include <stdio.h>
#include <string.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

static void test_handoff_random_ram(void)
{
    boot_handoff_t h;
    memset(&h, 0xA5, sizeof h);
    CHECK(boot_decide(&h, false, true) == BOOT_RUN);
    CHECK(h.attempts == 1);
}

static void test_stay_flag_consumed(void)
{
    boot_handoff_t h;
    memset(&h, 0xA5, sizeof h);
    boot_handoff_sanitize(&h);
    boot_handoff_request_stay(&h);
    CHECK(boot_decide(&h, false, true) == BOOT_STAY_FLAG);
    CHECK(boot_decide(&h, false, true) == BOOT_RUN);
}

static void test_key(void)
{
    boot_handoff_t h;
    memset(&h, 0, sizeof h);
    CHECK(boot_decide(&h, true, true) == BOOT_STAY_KEY);
    CHECK(h.attempts == 0);
}

static void test_crash_limit(void)
{
    boot_handoff_t h;
    memset(&h, 0, sizeof h);
    for (int i = 0; i < 5; i++) {
        CHECK(boot_decide(&h, false, true) == BOOT_RUN);
    }
    CHECK(boot_decide(&h, false, true) == BOOT_STAY_CRASH);
    boot_handoff_clear_attempts(&h);
    CHECK(boot_decide(&h, false, true) == BOOT_RUN);
}

static void test_no_image(void)
{
    boot_handoff_t h;
    memset(&h, 0, sizeof h);
    CHECK(boot_decide(&h, false, false) == BOOT_STAY_NO_IMAGE);
    CHECK(h.attempts == 0);
}

static void test_retry_rule(void)
{
    CHECK(!boot_should_retry(BOOT_STAY_CRASH, false, 29999));
    CHECK(boot_should_retry(BOOT_STAY_CRASH, false, 30000));
    CHECK(!boot_should_retry(BOOT_STAY_CRASH, true, 60000));
    CHECK(!boot_should_retry(BOOT_STAY_KEY, false, 60000));
    CHECK(!boot_should_retry(BOOT_STAY_NO_IMAGE, false, 60000));
}

int main(void)
{
    test_handoff_random_ram();
    test_stay_flag_consumed();
    test_key();
    test_crash_limit();
    test_no_image();
    test_retry_rule();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("test_boot_handoff: all passed\n");
    return 0;
}
