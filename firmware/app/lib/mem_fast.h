/*
 * Word-wise memset/memcpy for the application (no HAL).
 *
 * newlib-nano's memset/memcpy are byte loops (~7 cycles per byte on the board): the receiver reset
 * cleared ~5.6 KB in 39128 cycles, a quarter of a 1 ms block. In the firmware, mem_fast.c defines
 * the standard memset and memcpy, which override the library's archive members. Host tests build the
 * same source with MEM_FAST_PREFIX (e.g. mf_), so the host's own memset/memcpy stay in use.
 */
#ifndef MEM_FAST_H
#define MEM_FAST_H

#include <stddef.h>

#ifdef MEM_FAST_PREFIX
#define MEM_FAST_CAT2(a, b) a##b
#define MEM_FAST_CAT(a, b) MEM_FAST_CAT2(a, b)
#define MEM_FAST_NAME(x) MEM_FAST_CAT(MEM_FAST_PREFIX, x)

void *MEM_FAST_NAME(memset)(void *dst, int c, size_t n);
void *MEM_FAST_NAME(memcpy)(void *restrict dst, const void *restrict src, size_t n);
#else
#define MEM_FAST_NAME(x) x
#endif

#endif /* MEM_FAST_H */
