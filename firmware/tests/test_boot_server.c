/* PC unit tests for app/boot/boot_server (command handling over a RAM "flash"). */
#include "boot_server.h"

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

static uint8_t g_region[APP_REGION_SIZE];
static uint8_t g_reply[BOOT_MAX_PAYLOAD + 16];
static uint32_t g_erased[64];
static unsigned g_erase_n, g_prog_n;
static bool g_prog_fail;
static boot_server_t g_srv;

static bool fake_erase(void *ctx, uint32_t page)
{
    (void)ctx;
    if (page >= 54) {
        return false;
    }
    if (g_erase_n < 64) {
        g_erased[g_erase_n] = page;
    }
    g_erase_n++;
    memset(g_region + page * 2048u, 0xFF, 2048);
    return true;
}

static bool fake_program(void *ctx, uint32_t off, const uint8_t *p, uint32_t n)
{
    (void)ctx;
    g_prog_n++;
    if (g_prog_fail) {
        return false;
    }
    memcpy(g_region + off, p, n);
    return true;
}

static bool fake_program_corrupt(void *ctx, uint32_t off, const uint8_t *p, uint32_t n)
{
    (void)ctx;
    memcpy(g_region + off, p, n);
    g_region[off] ^= 1;
    return true;
}

static void setup(void)
{
    memset(g_region, 0xFF, sizeof g_region);
    g_erase_n = g_prog_n = 0;
    g_prog_fail = false;
    memset(&g_srv, 0, sizeof g_srv);
    g_srv.ops.erase_page = fake_erase;
    g_srv.ops.program = fake_program;
    g_srv.ops.region = g_region;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Sends a request, decodes the reply; returns status (or -1 if no valid reply). Payload after status in rp. */
static boot_dec_t g_rdec;
static int request(uint8_t cmd, const uint8_t *pl, uint16_t len)
{
    size_t n = boot_server_handle(&g_srv, cmd, pl, len, g_reply, sizeof g_reply);
    if (n == 0) {
        return -1;
    }
    boot_dec_init(&g_rdec);
    int r = 0;
    for (size_t i = 0; i < n; i++) {
        r = boot_dec_byte(&g_rdec, g_reply[i]);
    }
    if (r != 1 || g_rdec.cmd != cmd || g_rdec.len < 1) {
        return -1;
    }
    return g_rdec.buf[0];
}

static int write_at(uint32_t off, const uint8_t *data, uint32_t n)
{
    static uint8_t pl[4 + BOOT_WRITE_MAX + 16];
    put32(pl, off);
    memcpy(pl + 4, data, n);
    return request(BOOT_CMD_WRITE, pl, (uint16_t)(4 + n));
}

static int erase_len(uint32_t length)
{
    uint8_t pl[4];
    put32(pl, length);
    return request(BOOT_CMD_ERASE, pl, 4);
}

static void test_hello(void)
{
    setup();
    CHECK(request(BOOT_CMD_HELLO, NULL, 0) == BOOT_ST_OK);
    const uint8_t *b = g_rdec.buf;
    CHECK(g_rdec.len == 1 + 1 + 4 + 4 + 2 + 5);
    CHECK(b[1] == BOOT_PROTO_VERSION);
    CHECK(get32(b + 2) == APP_BASE);
    CHECK(get32(b + 6) == APP_REGION_SIZE);
    CHECK((uint32_t)(b[10] | b[11] << 8) == 2048);
    CHECK(memcmp(b + 12, "1.0.0", 5) == 0);
    CHECK(request(BOOT_CMD_HELLO, g_reply, 1) == BOOT_ST_FRAME);
    CHECK(request(0x77, NULL, 0) == BOOT_ST_UNKNOWN);
}

static void test_write_range(void)
{
    setup();
    uint8_t d[16] = {0};
    CHECK(write_at(APP_REGION_SIZE - 8, d, 16) == BOOT_ST_RANGE);
    CHECK(write_at(4, d, 8) == BOOT_ST_RANGE);
    CHECK(write_at(0, d, 12) == BOOT_ST_RANGE);
    CHECK(write_at(0xFFFFFFF8u, d, 16) == BOOT_ST_RANGE);
    CHECK(g_prog_n == 0);
    CHECK(write_at(APP_REGION_SIZE - 16, d, 16) == BOOT_ST_OK);
    CHECK(g_prog_n == 1);
    CHECK(request(BOOT_CMD_WRITE, d, 2) == BOOT_ST_FRAME);
}

static void test_erase_range(void)
{
    setup();
    CHECK(erase_len(APP_REGION_SIZE + 1) == BOOT_ST_RANGE);
    CHECK(erase_len(0) == BOOT_ST_RANGE);
    CHECK(g_erase_n == 0);
    CHECK(erase_len(4097) == BOOT_ST_OK);
    CHECK(g_erase_n == 3);
    CHECK(g_erased[0] == 0 && g_erased[1] == 1 && g_erased[2] == 2);
    CHECK(erase_len(APP_REGION_SIZE) == BOOT_ST_OK);
    CHECK(g_erase_n == 3 + 54);
    CHECK(request(BOOT_CMD_ERASE, NULL, 0) == BOOT_ST_FRAME);
}

static void test_flash_error(void)
{
    setup();
    uint8_t d[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    g_prog_fail = true;
    CHECK(write_at(0, d, 8) == BOOT_ST_FLASH);
    g_prog_fail = false;
    CHECK(write_at(0, d, 8) == BOOT_ST_OK);
    /* Read-back mismatch: program claims success but stores something else. */
    g_srv.ops.program = fake_program_corrupt;
    CHECK(write_at(8, d, 8) == BOOT_ST_FLASH);
    g_srv.ops.program = fake_program;
}

static void make_image(uint8_t *img, uint32_t length)
{
    memset(img, 0, length);
    for (uint32_t i = 8; i < length; i++) {
        img[i] = (uint8_t)(i * 7u + 3u);
    }
    put32(img, 0x20008000u);
    put32(img + 4, 0x08004201u);
    app_desc_fill(img, length);
}

static void test_partial_never_valid(void)
{
    static uint8_t src[IMG_LEN];
    make_image(src, IMG_LEN);
    setup();
    CHECK(erase_len(IMG_LEN) == BOOT_ST_OK);
    CHECK(write_at(2048, src + 2048, 1024) == BOOT_ST_OK);
    CHECK(write_at(3072, src + 3072, 1024) == BOOT_ST_OK);
    CHECK(request(BOOT_CMD_VERIFY, NULL, 0) == BOOT_ST_INVALID);
    CHECK(request(BOOT_CMD_RUN, NULL, 0) == BOOT_ST_INVALID);
    CHECK(!g_srv.run_requested);
    CHECK(write_at(0, src, 1024) == BOOT_ST_OK);
    CHECK(write_at(1024, src + 1024, 1024) == BOOT_ST_OK);
    CHECK(request(BOOT_CMD_VERIFY, NULL, 0) == BOOT_ST_OK);
    CHECK(g_rdec.len == 9);
    CHECK(get32(g_rdec.buf + 1) == IMG_LEN);
    CHECK(get32(g_rdec.buf + 5) == app_image_crc(src, IMG_LEN));
    CHECK(!g_srv.run_requested);
    CHECK(request(BOOT_CMD_RUN, NULL, 0) == BOOT_ST_OK);
    CHECK(g_srv.run_requested);
}

int main(void)
{
    test_hello();
    test_write_range();
    test_erase_range();
    test_flash_error();
    test_partial_never_valid();
    if (g_failures) {
        printf("%d failures\n", g_failures);
        return 1;
    }
    printf("test_boot_server: all passed\n");
    return 0;
}
