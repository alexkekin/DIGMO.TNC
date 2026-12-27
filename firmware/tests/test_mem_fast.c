/* PC unit tests for app/lib/mem_fast (built as mf_memset / mf_memcpy, MEM_FAST_PREFIX=mf_). */
#include "mem_fast.h"
#include "test_util.h"

#include <stddef.h>
#include <stdint.h>

#define GUARD 0xA5u
#define PAD 8u
#define BUF_LEN 1100u

static const size_t lengths[] = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20,
    21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41,
    42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62,
    63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 127, 128, 129, 1000,
};
#define NLEN (sizeof lengths / sizeof lengths[0])

static void fill(uint8_t *b, size_t n, uint8_t v)
{
    for (size_t i = 0; i < n; i++) {
        b[i] = v;
    }
}

static void test_memset_all(void)
{
    static const int values[] = { 0, 0x5A, -1, 0x1FF };
    static _Alignas(16) uint8_t buf[BUF_LEN];
    for (size_t vi = 0; vi < sizeof values / sizeof values[0]; vi++) {
        const uint8_t want = (uint8_t)values[vi];
        for (size_t off = 0; off < 4; off++) {
            for (size_t li = 0; li < NLEN; li++) {
                const size_t n = lengths[li];
                fill(buf, BUF_LEN, GUARD);
                uint8_t *dst = buf + PAD + off;
                CHECK(mf_memset(dst, values[vi], n) == dst);
                for (size_t i = 0; i < BUF_LEN; i++) {
                    const int inside = i >= PAD + off && i < PAD + off + n;
                    CHECK_EQ_INT(buf[i], inside ? want : GUARD);
                }
            }
        }
    }
}

static void test_memcpy_all(void)
{
    static _Alignas(16) uint8_t src_buf[BUF_LEN];
    static _Alignas(16) uint8_t dst_buf[BUF_LEN];
    for (size_t i = 0; i < BUF_LEN; i++) {
        src_buf[i] = (uint8_t)((i * 7u + 3u) & 0xFFu);
    }
    for (size_t doff = 0; doff < 4; doff++) {
        for (size_t soff = 0; soff < 4; soff++) {
            for (size_t li = 0; li < NLEN; li++) {
                const size_t n = lengths[li];
                fill(dst_buf, BUF_LEN, GUARD);
                uint8_t *dst = dst_buf + PAD + doff;
                const uint8_t *src = src_buf + PAD + soff;
                CHECK(mf_memcpy(dst, src, n) == dst);
                for (size_t i = 0; i < BUF_LEN; i++) {
                    const int inside = i >= PAD + doff && i < PAD + doff + n;
                    CHECK_EQ_INT(dst_buf[i], inside ? src[i - PAD - doff] : GUARD);
                }
                for (size_t i = 0; i < BUF_LEN; i++) {
                    CHECK_EQ_INT(src_buf[i], (uint8_t)((i * 7u + 3u) & 0xFFu));
                }
            }
        }
    }
}

int main(void)
{
    test_memset_all();
    test_memcpy_all();
    return test_summary("test_mem_fast");
}
