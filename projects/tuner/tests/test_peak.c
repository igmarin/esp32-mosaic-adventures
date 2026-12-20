// SPDX-License-Identifier: Apache-2.0
// Unit tests for app_pitch_refine_peak(), driven with exact correlation values.

#include "app_pitch_peak.h"
#include "check.h"

#include <math.h>
#include <stdio.h>

/** Slack on the half-sample offset bound for float rounding. */
#define OFFSET_SLACK 1e-4f

/**
 * Refine the peak `a`, `b`, `c` and check the documented guarantees.
 *
 * @param a      Correlation one lag before the peak.
 * @param b      Correlation at the peak.
 * @param c      Correlation one lag after the peak.
 * @param height Receives the interpolated height.
 * @return The offset.
 */
static float refine_checked(float a, float b, float c, float *height)
{
    const float nsdf[3] = {a, b, c};
    const float d = app_pitch_refine_peak(nsdf, 1, height);
    CHECK(isfinite(d));
    CHECK(fabsf(d) <= 0.5f + OFFSET_SLACK);
    CHECK(isfinite(*height));
    CHECK(*height >= b);
    /* Correlations are at most 1; the cosine is capped there and the parabola adds at most 0.25. */
    CHECK(*height <= 1.25f + 1e-6f);
    return d;
}

/** A pure cosine with seven samples per period is located exactly. */
static void test_cosine_exact(void)
{
    const float w = 6.2831853f / 7.0f;
    const float offset = 0.3f;
    float height = 0.0f;
    const float d = refine_checked(cosf(w * (-1.0f - offset)), cosf(w * -offset), cosf(w * (1.0f - offset)), &height);
    CHECK(fabsf(d - offset) < 1e-3f);
    CHECK(fabsf(height - 1.0f) < 1e-3f);
}

/** k just above -1 (period near two samples): the uncapped cosine fit puts the height near 2000. */
static void test_k_near_minus_one(void)
{
    float height = 0.0f;
    refine_checked(-1.0f, 0.335f, 0.33f, &height);
    CHECK(height <= 1.0f);
    for (int e = 1; e <= 23; e++) {
        refine_checked(-1.0f, 1.0f, -1.0f + ldexpf(1.0f, -e), &height);
    }
}

/** k rounds to 1 on a flat top: the parabola has no curvature and must not divide by zero. */
static void test_flat_top(void)
{
    float height = 0.0f;
    refine_checked(nextafterf(1.0f, 0.0f), 1.0f, 1.0f, &height);
    CHECK(fabsf(height - 1.0f) < 1e-6f);
}

/** k just below 1: the cosine is very wide and its offset tends to half a sample. */
static void test_k_near_plus_one(void)
{
    for (int e = 1; e <= 23; e++) {
        float height = 0.0f;
        const float d = refine_checked(1.0f - ldexpf(1.0f, -e), 1.0f, 1.0f, &height);
        CHECK(d > 0.49f);
    }
}

/** Every valid peak on a grid of correlation values keeps the guarantees. */
static void test_grid(void)
{
    for (int ib = 1; ib <= 100; ib++) {
        const float b = (float)ib / 100.0f;
        for (int ia = 0; ia <= 200; ia++) {
            const float a = -1.0f + (float)ia / 100.0f;
            for (int ic = 0; ic <= 200; ic++) {
                const float c = -1.0f + (float)ic / 100.0f;
                if (a < b && c <= b) {
                    float height = 0.0f;
                    refine_checked(a, b, c, &height);
                }
            }
        }
    }
}

int main(void)
{
    test_cosine_exact();
    test_k_near_minus_one();
    test_flat_top();
    test_k_near_plus_one();
    test_grid();
    puts("test_peak: all passed");
    return 0;
}
