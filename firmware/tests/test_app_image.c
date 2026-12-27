/* PC unit tests for app/boot/app_image (image descriptor and CRC-32). */
#include "app_image.h"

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

#define IMG_LEN 4096u

static uint8_t g_img[APP_REGION_SIZE + 16];

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void make(uint8_t *img, uint32_t length, uint32_t sp, uint32_t reset)
{
    memset(img, 0, length);
    for (uint32_t i = 8; i < length; i++) {
        img[i] = (uint8_t)(i * 7u + 3u);
    }
    put32(img, sp);
    put32(img + 4, reset);
    app_desc_fill(img, length);
}

static void test_crc32_check_value(void)
{
    CHECK(~app_crc32_update(0xFFFFFFFFu, (const uint8_t *)"123456789", 9) == 0xCBF43926u);
}

static void test_fill_then_check_ok(void)
{
    make(g_img, IMG_LEN, 0x20008000u, 0x08004201u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_OK);
}

static void test_crc_ignores_descriptor(void)
{
    make(g_img, IMG_LEN, 0x20008000u, 0x08004201u);
    uint32_t c1 = app_image_crc(g_img, IMG_LEN);
    memset(g_img + APP_DESC_OFFSET, 0x5A, sizeof(app_desc_t));
    CHECK(app_image_crc(g_img, IMG_LEN) == c1);
    app_desc_fill(g_img, IMG_LEN);
    CHECK(app_image_crc(g_img, IMG_LEN) == c1);
}

static void test_one_bit_flip_bad_crc(void)
{
    make(g_img, IMG_LEN, 0x20008000u, 0x08004201u);
    g_img[3000] ^= 0x01;
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_CRC);
}

static void test_partial_never_valid(void)
{
    static uint8_t src[IMG_LEN];
    make(src, IMG_LEN, 0x20008000u, 0x08004201u);
    memset(g_img, 0xFF, IMG_LEN);
    for (uint32_t off = 2048; off < IMG_LEN; off += 2048) {
        memcpy(g_img + off, src + off, 2048);
    }
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_NO_DESC);
    /* Page 0 written, page 1 still erased: CRC must fail. */
    memcpy(g_img, src, 2048);
    memset(g_img + 2048, 0xFF, 2048);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_CRC);
}

static void test_length_limits(void)
{
    make(g_img, IMG_LEN, 0x20008000u, 0x08004201u);
    put32(g_img + APP_DESC_OFFSET + 4, APP_REGION_SIZE + 1u);
    CHECK(app_image_check(g_img, APP_REGION_SIZE + 16u, APP_BASE) == APP_BAD_LENGTH);
    make(g_img, IMG_LEN, 0x20008000u, 0x08004201u);
    CHECK(app_image_check(g_img, IMG_LEN - 1u, APP_BASE) == APP_BAD_LENGTH);
    put32(g_img + APP_DESC_OFFSET + 4, APP_DESC_OFFSET + 15u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_LENGTH);
}

static void test_vectors(void)
{
    make(g_img, IMG_LEN, 0x10000000u, 0x08004201u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_VECTORS);
    make(g_img, IMG_LEN, 0x20008000u, 0x08000101u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_VECTORS);
    make(g_img, IMG_LEN, 0x20008000u, 0x08004200u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_VECTORS);
    make(g_img, IMG_LEN, 0x20000000u, 0x08004201u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_VECTORS);
    make(g_img, IMG_LEN, 0x20008000u, 0x08004000u + IMG_LEN + 1u);
    CHECK(app_image_check(g_img, IMG_LEN, APP_BASE) == APP_BAD_VECTORS);
}

int main(void)
{
    test_crc32_check_value();
    test_fill_then_check_ok();
    test_crc_ignores_descriptor();
    test_one_bit_flip_bad_crc();
    test_partial_never_valid();
    test_length_limits();
    test_vectors();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("test_app_image: all passed\n");
    return 0;
}
