/* Minimal host test harness. */
#pragma once

#include <stdio.h>
#include <stdlib.h>

static int g_failures;
static int g_checks;

#define CHECK(cond)                                                        \
    do {                                                                   \
        g_checks++;                                                        \
        if (!(cond)) {                                                     \
            g_failures++;                                                  \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__,         \
                    __LINE__, #cond);                                      \
        }                                                                  \
    } while (0)

#define CHECK_EQ(a, b)                                                     \
    do {                                                                   \
        long long _a = (long long)(a), _b = (long long)(b);                \
        g_checks++;                                                        \
        if (_a != _b) {                                                    \
            g_failures++;                                                  \
            fprintf(stderr, "%s:%d: CHECK_EQ failed: %s (%lld) != %s "     \
                    "(%lld)\n", __FILE__, __LINE__, #a, _a, #b, _b);       \
        }                                                                  \
    } while (0)

#define RUN(test)                                                          \
    do {                                                                   \
        int _before = g_failures;                                          \
        test();                                                            \
        printf("%-48s %s\n", #test, g_failures == _before ? "PASS"         \
                                                          : "FAIL");       \
    } while (0)

#define TEST_EXIT()                                                        \
    do {                                                                   \
        printf("%d checks, %d failures\n", g_checks, g_failures);          \
        return g_failures ? EXIT_FAILURE : EXIT_SUCCESS;                   \
    } while (0)
