/* METRON shared test macros (host tests) */

#ifndef METRON_TEST_H
#define METRON_TEST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int test_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
            test_failures++;                                                 \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        long long _a = (long long)(a);                                        \
        long long _b = (long long)(b);                                        \
        if (_a != _b) {                                                      \
            printf("FAIL %s:%d: %s == %s (%lld != %lld)\n", __FILE__,         \
                   __LINE__, #a, #b, _a, _b);                                 \
            test_failures++;                                                 \
        }                                                                    \
    } while (0)

#define CHECK_STR(a, b)                                                      \
    do {                                                                     \
        const char *_a = (a);                                                 \
        const char *_b = (b);                                                 \
        if (!_a || strcmp(_a, _b) != 0) {                                     \
            printf("FAIL %s:%d: \"%s\" == \"%s\"\n", __FILE__, __LINE__,      \
                   _a ? _a : "(null)", _b);                                   \
            test_failures++;                                                 \
        }                                                                    \
    } while (0)

#define TEST_MAIN()                                                          \
    int main(void)                                                           \
    {                                                                        \
        run_tests();                                                         \
        if (test_failures) {                                                 \
            printf("%d check(s) FAILED\n", test_failures);                    \
            return 1;                                                        \
        }                                                                    \
        printf("all checks passed\n");                                       \
        return 0;                                                            \
    }

#endif /* METRON_TEST_H */
