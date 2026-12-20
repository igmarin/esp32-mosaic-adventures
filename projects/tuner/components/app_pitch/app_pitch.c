// SPDX-License-Identifier: Apache-2.0

#include "app_pitch.h"

#include <math.h>
#include <stdlib.h>

/** Taps of the decimation filter (odd, so the filter is symmetric). */
#define FIR_TAPS 65
/** Decimation factor from 48 kHz to APP_PITCH_RATE_HZ. */
#define DECIMATION 6
/** Cutoff of the decimation filter, in Hz at 48 kHz. */
#define FIR_CUTOFF_HZ 3000.0f

/** Lowest and highest detectable fundamental, in Hz. */
#define FREQ_MIN_HZ 27
#define FREQ_MAX_HZ 1050
/** Longest lag searched, in samples; the array holds lags 0..MAX_LAG (same as mpm() at FREQ_MIN_HZ). */
#define MAX_LAG (APP_PITCH_RATE_HZ / FREQ_MIN_HZ + 2)

/** A window quieter than this RMS (full scale is 1) holds no note. */
#define RMS_MIN 0.003f
/** The best normalized correlation peak must reach this, or the sound is not pitched. */
#define CLARITY_MIN 0.8f
/** The first peak reaching this fraction of the highest peak is the period (McLeod's k). */
#define PEAK_FRACTION 0.9f

/**
 * Second pass: low-pass at this multiple of the first result, never above LOWPASS_MAX_HZ.
 * Too few harmonics make low notes noisy; too many bring back the inharmonic bias on high notes.
 */
#define LOWPASS_RATIO 5.0f
#define LOWPASS_MAX_HZ 2000.0f
/** Second pass: samples dropped while the low-pass settles. */
#define SETTLE_SAMPLES 256
/** Second pass searches the first result within plus or minus this fraction. */
#define REFINE_SPAN 0.1f

struct app_pitch {
    float fir[FIR_TAPS];              /**< Low-pass coefficients, DC gain 1. */
    float history[FIR_TAPS - 1];      /**< Last left-channel samples of the previous block. */
    float nsdf[MAX_LAG + 1];          /**< Normalized correlation by lag. */
    float filtered[APP_PITCH_WINDOW]; /**< Window after the second-pass low-pass. */
    float rms;                        /**< RMS of the last window given to app_pitch_detect(). */
    float clarity;                    /**< First-pass peak clarity of that window, 0 when none. */
};

app_pitch_t *app_pitch_create(void)
{
    app_pitch_t *p = calloc(1, sizeof *p);
    if (p == NULL) {
        return NULL;
    }
    /* Blackman-windowed sinc; sum normalized to 1 so a constant passes unchanged. */
    const float two_pi = 6.2831853f;
    const float fc = FIR_CUTOFF_HZ / 48000.0f;
    const float mid = (FIR_TAPS - 1) / 2.0f;
    float sum = 0.0f;
    for (int k = 0; k < FIR_TAPS; k++) {
        float x = (float)k - mid;
        float sinc = x == 0.0f ? 2.0f * fc : sinf(two_pi * fc * x) / (3.14159265f * x);
        float w = 0.42f - 0.5f * cosf(two_pi * (float)k / (FIR_TAPS - 1)) +
                  0.08f * cosf(2.0f * two_pi * (float)k / (FIR_TAPS - 1));
        p->fir[k] = sinc * w;
        sum += p->fir[k];
    }
    for (int k = 0; k < FIR_TAPS; k++) {
        p->fir[k] /= sum;
    }
    return p;
}

void app_pitch_destroy(app_pitch_t *pitch)
{
    free(pitch);
}

void app_pitch_decimate(app_pitch_t *pitch, const int16_t *stereo, size_t frames, float *out)
{
    /* Left sample at index i, where negative i reaches into the previous block. */
#define LEFT(i) ((i) < 0 ? pitch->history[FIR_TAPS - 1 + (i)] : (float)stereo[2 * (size_t)(i)] / 32768.0f)
    for (size_t j = 0; j < frames / DECIMATION; j++) {
        long newest = (long)(j * DECIMATION + DECIMATION - 1);
        float acc = 0.0f;
        for (int k = 0; k < FIR_TAPS; k++) {
            acc += pitch->fir[k] * LEFT(newest - k);
        }
        out[j] = acc;
    }
    /* Keep the last FIR_TAPS - 1 samples for the next block. */
    float next[FIR_TAPS - 1];
    for (int m = 0; m < FIR_TAPS - 1; m++) {
        long i = (long)frames - (FIR_TAPS - 1) + m;
        next[m] = LEFT(i);
    }
    for (int m = 0; m < FIR_TAPS - 1; m++) {
        pitch->history[m] = next[m];
    }
#undef LEFT
}

/**
 * Two cascaded biquad low-pass sections (Q = 0.7071), run in place from zero state.
 *
 * @param x  Samples, replaced by the filtered samples.
 * @param n  Number of samples.
 * @param fc Cutoff in Hz, below half of APP_PITCH_RATE_HZ.
 */
static void lowpass_x2(float *x, size_t n, float fc)
{
    const float w = 6.2831853f * fc / APP_PITCH_RATE_HZ;
    const float c = cosf(w);
    const float alpha = sinf(w) / (2.0f * 0.7071f);
    const float a0 = 1.0f + alpha;
    const float b0 = (1.0f - c) / 2.0f / a0;
    const float b1 = (1.0f - c) / a0;
    const float a1 = -2.0f * c / a0;
    const float a2 = (1.0f - alpha) / a0;
    for (int pass = 0; pass < 2; pass++) {
        float x1 = 0.0f, x2 = 0.0f, y1 = 0.0f, y2 = 0.0f;
        for (size_t i = 0; i < n; i++) {
            float v = x[i];
            float o = b0 * v + b1 * x1 + b0 * x2 - a1 * y1 - a2 * y2;
            x2 = x1;
            x1 = v;
            y2 = y1;
            y1 = o;
            x[i] = o;
        }
    }
}

/**
 * McLeod pitch method on one buffer.
 *
 * Computes the normalized square difference function, skips its first positive lobe,
 * takes the first local peak that reaches PEAK_FRACTION of the highest peak and
 * refines it with a parabola.
 *
 * @param nsdf    Scratch array of MAX_LAG + 1 floats.
 * @param x       Samples.
 * @param n       Number of samples, above MAX_LAG.
 * @param fmin    Lowest frequency to accept in Hz, at least FREQ_MIN_HZ.
 * @param fmax    Highest frequency to accept in Hz.
 * @param hz      Receives the frequency in Hz when the result is true.
 * @param clarity Receives the correlation at the chosen peak (0 to 1) when the result is true.
 * @return true when a peak was found.
 */
static bool mpm(float *nsdf, const float *x, size_t n, float fmin, float fmax, float *hz, float *clarity)
{
    const int tmax = (int)(APP_PITCH_RATE_HZ / fmin) + 2;
    int tmin = (int)(APP_PITCH_RATE_HZ / fmax);

    /* m(t) = sum of x[i]^2 + x[i+t]^2 over i < n - t; it shrinks by two squares per lag. */
    float m = 0.0f;
    for (size_t i = 0; i < n; i++) {
        m += 2.0f * x[i] * x[i];
    }
    nsdf[0] = 1.0f;
    for (int t = 1; t <= tmax; t++) {
        m -= x[t - 1] * x[t - 1] + x[n - (size_t)t] * x[n - (size_t)t];
        float r = 0.0f;
        for (size_t i = 0; i < n - (size_t)t; i++) {
            r += x[i] * x[i + (size_t)t];
        }
        nsdf[t] = m > 0.0f ? 2.0f * r / m : 0.0f;
    }

    int t = 1;
    while (t < tmax && nsdf[t] > 0.0f) {
        t++;
    }
    if (tmin < t) {
        tmin = t;
    }
    float top = 0.0f;
    for (int i = tmin; i < tmax; i++) {
        if (nsdf[i] > 0.0f && nsdf[i - 1] < nsdf[i] && nsdf[i] >= nsdf[i + 1] && nsdf[i] > top) {
            top = nsdf[i];
        }
    }
    if (top <= 0.0f) {
        return false;
    }
    for (int i = tmin; i < tmax; i++) {
        if (nsdf[i] > 0.0f && nsdf[i - 1] < nsdf[i] && nsdf[i] >= nsdf[i + 1] && nsdf[i] >= PEAK_FRACTION * top) {
            float a = nsdf[i - 1], b = nsdf[i], c = nsdf[i + 1];
            /* a < b >= c, so the denominator is negative. */
            float d = (a - c) / (2.0f * (a - 2.0f * b + c));
            *hz = APP_PITCH_RATE_HZ / ((float)i + d);
            *clarity = b;
            return true;
        }
    }
    return false;
}

void app_pitch_levels(const app_pitch_t *pitch, float *rms, float *clarity)
{
    *rms = pitch->rms;
    *clarity = pitch->clarity;
}

bool app_pitch_detect(app_pitch_t *pitch, const float window[APP_PITCH_WINDOW], float *hz)
{
    float energy = 0.0f;
    for (int i = 0; i < APP_PITCH_WINDOW; i++) {
        energy += window[i] * window[i];
    }
    pitch->rms = sqrtf(energy / APP_PITCH_WINDOW);
    pitch->clarity = 0.0f;
    if (energy / APP_PITCH_WINDOW < RMS_MIN * RMS_MIN) {
        return false;
    }

    float first = 0.0f, clarity = 0.0f;
    bool found = mpm(pitch->nsdf, window, APP_PITCH_WINDOW, FREQ_MIN_HZ, FREQ_MAX_HZ, &first, &clarity);
    if (found) {
        pitch->clarity = clarity;
    }
    if (!found || clarity < CLARITY_MIN) {
        return false;
    }

    /* Strings are slightly inharmonic, which pulls the first pass a few cents sharp; a low-pass that keeps
     * only the lowest few harmonics (about five) gives a cleaner period, and the cap keeps the cutoff low
     * enough on high notes to cut the inharmonic upper harmonics. */
    for (int i = 0; i < APP_PITCH_WINDOW; i++) {
        pitch->filtered[i] = window[i];
    }
    float cutoff = fminf(LOWPASS_RATIO * first, LOWPASS_MAX_HZ);
    lowpass_x2(pitch->filtered, APP_PITCH_WINDOW, cutoff);
    float lo = fmaxf(FREQ_MIN_HZ, first * (1.0f - REFINE_SPAN));
    float second = 0.0f;
    if (mpm(pitch->nsdf, pitch->filtered + SETTLE_SAMPLES, APP_PITCH_WINDOW - SETTLE_SAMPLES, lo,
            first * (1.0f + REFINE_SPAN), &second, &clarity)) {
        first = second;
    }
    *hz = first;
    return true;
}
