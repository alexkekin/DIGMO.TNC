/*
 * Word-wise memset/memcpy (see mem_fast.h). Byte head until the destination is word-aligned, then
 * four words per iteration, then single words, then a byte tail. In the firmware this file is built
 * with -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns and outside LTO, so the loops
 * below are never turned back into calls to memset/memcpy (that would recurse).
 */
#include "mem_fast.h"

#include <stdint.h>
#include <string.h> /* the standard prototypes, which the unprefixed definitions must match */

typedef uint32_t __attribute__((may_alias)) word_t;
/* a word read from any address: the Cortex-M4 handles unaligned LDR in hardware */
typedef struct __attribute__((packed, may_alias)) {
    uint32_t v;
} uword_t;

void *MEM_FAST_NAME(memset)(void *dst, int c, size_t n)
{
    uint8_t *p = dst;
    const uint8_t b = (uint8_t)c;
    while (n > 0u && ((uintptr_t)p & 3u) != 0u) {
        *p++ = b;
        n--;
    }
    const uint32_t w = 0x01010101u * b;
    word_t *q = (word_t *)(void *)p;
    while (n >= 16u) {
        q[0] = w;
        q[1] = w;
        q[2] = w;
        q[3] = w;
        q += 4;
        n -= 16u;
    }
    while (n >= 4u) {
        *q++ = w;
        n -= 4u;
    }
    p = (uint8_t *)q;
    while (n > 0u) {
        *p++ = b;
        n--;
    }
    return dst;
}

void *MEM_FAST_NAME(memcpy)(void *restrict dst, const void *restrict src, size_t n)
{
    uint8_t *d = dst;
    const uint8_t *s = src;
    while (n > 0u && ((uintptr_t)d & 3u) != 0u) {
        *d++ = *s++;
        n--;
    }
    word_t *dw = (word_t *)(void *)d;
    if (((uintptr_t)s & 3u) == 0u) {
        const word_t *sw = (const word_t *)(const void *)s;
        while (n >= 16u) {
            dw[0] = sw[0];
            dw[1] = sw[1];
            dw[2] = sw[2];
            dw[3] = sw[3];
            dw += 4;
            sw += 4;
            n -= 16u;
        }
        while (n >= 4u) {
            *dw++ = *sw++;
            n -= 4u;
        }
        s = (const uint8_t *)sw;
    } else {
        const uword_t *su = (const uword_t *)(const void *)s;
        while (n >= 4u) {
            *dw++ = su->v;
            su++;
            n -= 4u;
        }
        s = (const uint8_t *)su;
    }
    d = (uint8_t *)dw;
    while (n > 0u) {
        *d++ = *s++;
        n--;
    }
    return dst;
}
