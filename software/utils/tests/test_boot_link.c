/* PC unit tests for the bootloader protocol client against the fake bootloader. */
#include <string.h>

#include "boot_link.h"
#include "boot_proto.h"
#include "fake_boot.h"
#include "test_util.h"

#define IMG_LEN 3000u

static uint8_t g_region[APP_REGION_SIZE];

static void make_image(uint8_t *img, uint32_t length)
{
    memset(img, 0xA5, length);
    memset(img, 0, APP_DESC_OFFSET);
    uint32_t sp = 0x20008000u, reset = APP_BASE + 0x400u + 1u;
    memcpy(img, &sp, 4); /* little endian host (x86/ARM) */
    memcpy(img + 4, &reset, 4);
    app_desc_fill(img, length);
}

static void test_hello(void)
{
    transport_t *t = fake_boot_open(g_region);
    boot_hello_t h;
    CHECK(boot_hello(t, &h, 1000) == LINK_OK);
    CHECK(h.proto == 1);
    CHECK(h.app_base == 0x08004000u);
    CHECK(h.region == 110592u);
    CHECK(h.page == 2048);
    CHECK(strcmp(h.version, "1.0.0") == 0);
}

static void test_write_verify_run(void)
{
    static uint8_t img[IMG_LEN];
    transport_t *t = fake_boot_open(g_region);
    uint8_t st = 0xEE;
    make_image(img, IMG_LEN);
    CHECK(boot_erase(t, IMG_LEN, BOOT_LINK_ERASE_TIMEOUT_MS, &st) == LINK_OK && st == BOOT_ST_OK);
    for (uint32_t off = 0; off < IMG_LEN; off += BOOT_WRITE_MAX) {
        uint32_t n = IMG_LEN - off < BOOT_WRITE_MAX ? IMG_LEN - off : BOOT_WRITE_MAX;
        st = 0xEE;
        CHECK(boot_write(t, off, img + off, n, 1000, &st) == LINK_OK && st == BOOT_ST_OK);
    }
    uint32_t len = 0, crc = 0;
    CHECK(boot_verify(t, &len, &crc, 1000, &st) == LINK_OK && st == BOOT_ST_OK);
    CHECK(len == IMG_LEN);
    CHECK(crc == app_image_crc(img, IMG_LEN));
    CHECK(boot_run(t, 1000, &st) == LINK_OK && st == BOOT_ST_OK);
    const fake_boot_stats_t *s = fake_boot_stats();
    CHECK(s->runs == 1 && s->erases == 1 && s->writes == 3);
    CHECK(s->order[0] == 0 && s->order[1] == 1024 && s->order[2] == 2048);
}

static void test_status_passthrough(void)
{
    static uint8_t img[IMG_LEN];
    transport_t *t = fake_boot_open(g_region);
    uint8_t st = 0xEE;
    make_image(img, IMG_LEN);
    fake_boot_fail_program(true);
    CHECK(boot_write(t, 0, img, 1024, 1000, &st) == LINK_OK);
    CHECK(st == BOOT_ST_FLASH);
    fake_boot_fail_program(false);
    /* nothing valid in flash: VERIFY and RUN are refused, still LINK_OK */
    uint32_t len = 7, crc = 7;
    CHECK(boot_verify(t, &len, &crc, 1000, &st) == LINK_OK && st == BOOT_ST_INVALID);
    CHECK(len == 7 && crc == 7);
    CHECK(boot_run(t, 1000, &st) == LINK_OK && st == BOOT_ST_INVALID);
    CHECK(fake_boot_stats()->runs == 0);
}

static void test_timeout(void)
{
    static uint8_t img[IMG_LEN];
    transport_t *t = fake_boot_open(g_region);
    uint8_t st = 0xEE;
    make_image(img, IMG_LEN);
    fake_boot_drop_after_writes(0);
    CHECK(boot_write(t, 0, img, 1024, 500, &st) == LINK_TIMEOUT);
    CHECK(st == 0xEE);
    CHECK(t->now_ms(t) >= 500);
}

static void test_corrupt_detected(void)
{
    static uint8_t img[IMG_LEN];
    transport_t *t = fake_boot_open(g_region);
    uint8_t st = 0xEE;
    make_image(img, IMG_LEN);
    fake_boot_corrupt_at(1500);
    for (uint32_t off = 0; off < IMG_LEN; off += BOOT_WRITE_MAX) {
        uint32_t n = IMG_LEN - off < BOOT_WRITE_MAX ? IMG_LEN - off : BOOT_WRITE_MAX;
        CHECK(boot_write(t, off, img + off, n, 1000, &st) == LINK_OK && st == BOOT_ST_OK);
    }
    uint32_t len, crc;
    CHECK(boot_verify(t, &len, &crc, 1000, &st) == LINK_OK && st == BOOT_ST_INVALID);
}

int main(void)
{
    test_hello();
    test_write_verify_run();
    test_status_passthrough();
    test_timeout();
    test_corrupt_detected();
    if (g_failures != 0) {
        printf("%d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_boot_link: all passed\n");
    return 0;
}
