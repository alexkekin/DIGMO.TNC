/* Shared test helpers for the digmo unit tests. */
#ifndef DIGMO_TEST_UTIL_H
#define DIGMO_TEST_UTIL_H

#include <stdio.h>

static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
        }                                                                    \
    } while (0)

#endif
