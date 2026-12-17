// SPDX-License-Identifier: Apache-2.0
#ifndef CHECK_H
#define CHECK_H

#include <stdio.h>
#include <stdlib.h>

/**
 * Assert that a condition holds in a unit test.
 *
 * On failure, prints the file, line and expression to stderr and ends the test
 * program with exit status 1. The condition is evaluated exactly once.
 *
 * @param condition Expression expected to be true.
 */
#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #condition);                              \
            exit(1);                                                                                                   \
        }                                                                                                              \
    } while (0)

#endif
