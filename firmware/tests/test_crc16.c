/* PC unit tests for app/ax25/crc16. */
#include "crc16.h"
#include "test_util.h"

#include <string.h>

static void test_check_value(void)
{
    /* CRC-16/X-25 catalogue check value for "123456789" */
    const char *s = "123456789";
    CHECK_EQ_INT(crc16_fcs((const uint8_t *)s, strlen(s)), 0x906E);
}

static void test_empty(void)
{
    CHECK_EQ_INT(crc16_fcs(NULL, 0), 0x0000);
}

static void test_residue_with_fcs_appended(void)
{
    uint8_t buf[64];
    rng_seed(1);
    for (int n = 1; n < 60; n++) {
        for (int i = 0; i < n; i++) {
            buf[i] = (uint8_t)rng_u32();
        }
        uint16_t fcs = crc16_fcs(buf, (size_t)n);
        buf[n] = (uint8_t)(fcs & 0xFF);   /* low byte first on air */
        buf[n + 1] = (uint8_t)(fcs >> 8);
        CHECK_EQ_INT(crc16_update(CRC16_INIT, buf, (size_t)n + 2), CRC16_RESIDUE);
        buf[n / 2] ^= 0x10;               /* single-bit error must be detected */
        CHECK(crc16_update(CRC16_INIT, buf, (size_t)n + 2) != CRC16_RESIDUE);
    }
}

/* Bitwise reference (reflected 0x8408): both builds of crc16.c (byte table, and CRC16_SMALL
   used by the bootloader) must match it on random buffers and arbitrary start values. */
static uint16_t ref_update(uint16_t crc, const uint8_t *p, size_t n)
{
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++) {
            crc = (uint16_t)((crc & 1u) ? (crc >> 1) ^ 0x8408u : crc >> 1);
        }
    }
    return crc;
}

static void test_matches_bitwise_reference(void)
{
    static uint8_t buf[1100];
    rng_seed(7);
    for (int iter = 0; iter < 200; iter++) {
        size_t n = rng_u32() % sizeof buf;
        for (size_t i = 0; i < n; i++) {
            buf[i] = (uint8_t)rng_u32();
        }
        uint16_t start = (uint16_t)rng_u32();
        CHECK_EQ_INT(crc16_update(start, buf, n), ref_update(start, buf, n));
        CHECK_EQ_INT(crc16_fcs(buf, n), (uint16_t)(ref_update(CRC16_INIT, buf, n) ^ 0xFFFFu));
    }
}

static void test_incremental_equals_bulk(void)
{
    const uint8_t data[] = { 0x82, 0xA0, 0xA4, 0xA6, 0x40, 0x40, 0x60, 0x03, 0xF0, 0x3A };
    uint16_t crc = CRC16_INIT;
    for (size_t i = 0; i < sizeof data; i++) {
        crc = crc16_update(crc, &data[i], 1);
    }
    CHECK_EQ_INT(crc, crc16_update(CRC16_INIT, data, sizeof data));
}

/* The inline one-byte step equals crc16_update over that byte, for every byte and many states. */
static void test_byte_step(void)
{
    int bad = 0;
    for (uint32_t c = 0; c < 0x10000u; c += 257u) {
        for (unsigned b = 0; b < 256u; b++) {
            uint8_t v = (uint8_t)b;
            bad += crc16_byte((uint16_t)c, v) != crc16_update((uint16_t)c, &v, 1u);
        }
    }
    CHECK_EQ_INT(bad, 0);
}

int main(void)
{
    test_check_value();
    test_empty();
    test_residue_with_fcs_appended();
    test_incremental_equals_bulk();
    test_matches_bitwise_reference();
    test_byte_step();
    return test_summary("test_crc16");
}
