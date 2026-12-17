// SPDX-License-Identifier: Apache-2.0
#ifndef PLUCK_H
#define PLUCK_H

/**
 * @file
 * Synthetic input for the pitch tests: plucked strings and noise.
 */

#include <math.h>
#include <stddef.h>

/** Next value of a xorshift32 generator, in (0, 1). */
static inline float pluck_uniform(unsigned *state)
{
    unsigned x = *state ? *state : 1u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return ((float)(x >> 8) + 0.5f) / 16777216.0f;
}

/** Next normally distributed value (mean 0, deviation 1). */
static inline float pluck_gauss(unsigned *state)
{
    float u = pluck_uniform(state);
    float v = pluck_uniform(state);
    return sqrtf(-2.0f * logf(u)) * cosf(6.2831853f * v);
}

/**
 * Fill a buffer with white Gaussian noise.
 *
 * @param out Receives `n` samples.
 * @param n Number of samples.
 * @param rms Root mean square of the noise.
 * @param seed Generator seed; the same seed gives the same noise.
 */
static inline void white_noise(float *out, size_t n, float rms, unsigned seed)
{
    unsigned state = seed;
    for (size_t i = 0; i < n; i++) {
        out[i] = rms * pluck_gauss(&state);
    }
}

/**
 * Synthesize a plucked string as a microphone would hear it.
 *
 * Sums 24 decaying harmonics with amplitude 1/k and a slightly stretched
 * frequency `k * hz * sqrt(1 + 5e-5 k^2) / sqrt(1 + 5e-5)`, filters them with a
 * second-order high-pass at `cut_hz`, adds noise and scales the peak to 0.5.
 * Harmonics above 0.45 times the rate are left out.
 *
 * @param out Receives `n` samples.
 * @param n Number of samples.
 * @param rate Sample rate in Hz.
 * @param hz Fundamental frequency in Hz.
 * @param cut_hz High-pass corner frequency in Hz.
 * @param snr_db Signal to noise ratio in dB, measured before scaling.
 * @param seed Generator seed for phases and noise.
 */
static inline void pluck(float *out, size_t n, float rate, float hz, float cut_hz, float snr_db, unsigned seed)
{
    const float two_pi = 6.2831853f;
    unsigned state = seed;
    for (size_t i = 0; i < n; i++) {
        out[i] = 0.0f;
    }
    for (int k = 1; k <= 24; k++) {
        float fk = (float)k * hz * sqrtf(1.0f + 5e-5f * (float)(k * k)) / sqrtf(1.0f + 5e-5f);
        if (fk > rate * 0.45f) {
            break;
        }
        float r = (fk / cut_hz) * (fk / cut_hz);
        float amp = (1.0f / (float)k) * r / sqrtf(1.0f + r * r);
        float phase = two_pi * pluck_uniform(&state);
        float decay = 0.6f * sqrtf((float)k);
        for (size_t i = 0; i < n; i++) {
            float t = (float)i / rate;
            out[i] += amp * expf(-decay * t) * sinf(two_pi * fk * t + phase);
        }
    }
    float sum = 0.0f;
    for (size_t i = 0; i < n; i++) {
        sum += out[i] * out[i];
    }
    float sigma = sqrtf(sum / (float)n) / powf(10.0f, snr_db / 20.0f);
    float peak = 0.0f;
    for (size_t i = 0; i < n; i++) {
        out[i] += sigma * pluck_gauss(&state);
        peak = fmaxf(peak, fabsf(out[i]));
    }
    for (size_t i = 0; i < n; i++) {
        out[i] *= 0.5f / peak;
    }
}

/**
 * Distance between two frequencies in cents.
 *
 * @param a Frequency in Hz, above 0.
 * @param b Reference frequency in Hz, above 0.
 * @return 1200 * log2(a / b); positive when a is higher than b.
 */
static inline float cents_between(float a, float b)
{
    return 1200.0f * log2f(a / b);
}

#endif
