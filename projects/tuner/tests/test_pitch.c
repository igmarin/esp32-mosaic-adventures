// SPDX-License-Identifier: Apache-2.0
// Unit tests for app_pitch. Run with: make -C projects/tuner/tests

#include "app_pitch.h"
#include "check.h"
#include "pluck.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/** Tuned frequencies of the bass strings B E A D G, then the guitar strings E A D G B E, in Hz. */
static const float STRINGS[] = {30.868f, 41.203f,  55.0f,    73.416f,  97.999f, 82.407f,
                                110.0f,  146.832f, 195.998f, 246.942f, 329.628f};
#define N_STRINGS (sizeof STRINGS / sizeof STRINGS[0])

static app_pitch_t *pitch;

/** Absolute error in cents of the detection of one synthetic pluck; fails the test when nothing is detected. */
static float pluck_error(float hz, float cut_hz, float snr_db, unsigned seed, float clip_gain)
{
    float window[APP_PITCH_WINDOW];
    pluck(window, APP_PITCH_WINDOW, APP_PITCH_RATE_HZ, hz, cut_hz, snr_db, seed);
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        window[i] = fmaxf(-1.0f, fminf(1.0f, window[i] * clip_gain));
    }
    float got = 0.0f;
    if (!app_pitch_detect(pitch, window, &got)) {
        fprintf(stderr, "no detection at %.3f Hz (cut %.0f Hz, SNR %.0f dB, seed %u)\n", hz, cut_hz, snr_db, seed);
        CHECK(0);
    }
    return fabsf(cents_between(got, hz));
}

/** Seeds tried for each string and detuning. */
#define SEEDS 10

/** Every string, detuned by -40, 0 and +40 cents, must stay within the limit for SEEDS different seeds. */
static void check_all_strings(const char *name, float cut_hz, float snr_db, float limit)
{
    static const float DETUNE[] = {-40.0f, 0.0f, 40.0f};
    float worst = 0.0f;
    unsigned seed = 1;
    for (size_t s = 0; s < N_STRINGS; s++) {
        for (size_t d = 0; d < 3; d++) {
            float hz = STRINGS[s] * powf(2.0f, DETUNE[d] / 1200.0f);
            for (int k = 0; k < SEEDS; k++) {
                float err = pluck_error(hz, cut_hz, snr_db, seed++, 1.0f);
                worst = fmaxf(worst, err);
                CHECK(err <= limit);
            }
        }
    }
    printf("%s: worst error %.2f cents (limit %.0f)\n", name, worst, limit);
}

static void test_all_strings_typical_mic(void)
{
    check_all_strings("test_all_strings_typical_mic", 150.0f, 20.0f, 3.0f);
}

static void test_all_strings_weak_bass(void)
{
    check_all_strings("test_all_strings_weak_bass", 300.0f, 10.0f, 5.0f);
}

static void test_highest_note(void)
{
    float worst = 0.0f;
    for (unsigned seed = 1; seed <= SEEDS; seed++) {
        float err = pluck_error(987.77f, 150.0f, 20.0f, seed, 1.0f);
        worst = fmaxf(worst, err);
        CHECK(err <= 5.0f);
    }
    printf("test_highest_note: worst error %.2f cents (limit 5)\n", worst);
}

static void test_clipped_pluck(void)
{
    float e1 = pluck_error(41.203f, 150.0f, 20.0f, 11, 4.0f);
    float e2 = pluck_error(110.0f, 150.0f, 20.0f, 12, 4.0f);
    printf("test_clipped_pluck: error %.2f and %.2f cents (limit 5)\n", e1, e2);
    CHECK(e1 <= 5.0f);
    CHECK(e2 <= 5.0f);
}

static void test_silence(void)
{
    float window[APP_PITCH_WINDOW] = {0};
    float hz = 0.0f;
    CHECK(!app_pitch_detect(pitch, window, &hz));
}

static void test_noise(void)
{
    float window[APP_PITCH_WINDOW];
    for (unsigned seed = 1; seed <= 20; seed++) {
        float hz = 0.0f;
        white_noise(window, APP_PITCH_WINDOW, 0.05f, seed);
        CHECK(!app_pitch_detect(pitch, window, &hz));
    }
}

static void test_quiet_hum(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f;
    /* Covers only the level threshold: a louder steady hum has a clear pitch and is reported as a note.
     * A sine of amplitude a has RMS a / sqrt(2). */
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        window[i] = 0.001f * sqrtf(2.0f) * sinf(6.2831853f * 60.0f * (float)i / APP_PITCH_RATE_HZ);
    }
    CHECK(!app_pitch_detect(pitch, window, &hz));
}

/** Root mean square of a window, computed on its own for comparison with app_pitch_levels(). */
static float window_rms(const float *window)
{
    float sum = 0.0f;
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        sum += window[i] * window[i];
    }
    return sqrtf(sum / APP_PITCH_WINDOW);
}

static void test_levels_before_detect(void)
{
    app_pitch_t *fresh = app_pitch_create();
    CHECK(fresh != NULL);
    float rms = 1.0f, clarity = 1.0f;
    app_pitch_levels(fresh, &rms, &clarity);
    CHECK(rms == 0.0f);
    CHECK(clarity == 0.0f);
    app_pitch_destroy(fresh);
}

static void test_levels_loud_pluck(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
    pluck(window, APP_PITCH_WINDOW, APP_PITCH_RATE_HZ, 110.0f, 150.0f, 20.0f, 31);
    CHECK(app_pitch_detect(pitch, window, &hz));
    app_pitch_levels(pitch, &rms, &clarity);
    CHECK(fabsf(rms - window_rms(window)) < 1e-4f);
    CHECK(clarity >= 0.8f && clarity <= 1.0f);
}

static void test_levels_quiet_window(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 1.0f;
    /* Same note as above first, so a stale clarity would show. */
    pluck(window, APP_PITCH_WINDOW, APP_PITCH_RATE_HZ, 110.0f, 150.0f, 20.0f, 31);
    CHECK(app_pitch_detect(pitch, window, &hz));
    white_noise(window, APP_PITCH_WINDOW, 0.001f, 5);
    CHECK(!app_pitch_detect(pitch, window, &hz));
    app_pitch_levels(pitch, &rms, &clarity);
    CHECK(fabsf(rms - window_rms(window)) < 1e-5f);
    CHECK(rms < 0.003f);
    CHECK(clarity == 0.0f);
}

static void test_levels_noise(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
    pluck(window, APP_PITCH_WINDOW, APP_PITCH_RATE_HZ, 110.0f, 150.0f, 20.0f, 31);
    CHECK(app_pitch_detect(pitch, window, &hz));
    white_noise(window, APP_PITCH_WINDOW, 0.05f, 1);
    CHECK(!app_pitch_detect(pitch, window, &hz));
    app_pitch_levels(pitch, &rms, &clarity);
    CHECK(fabsf(rms - window_rms(window)) < 1e-4f);
    CHECK(clarity > 0.0f && clarity < 0.8f);
}

/** Fill 48 kHz stereo with a sine on the left channel and zeros on the right. */
static void make_stereo_sine(int16_t *stereo, size_t frames, float hz, float amplitude)
{
    for (size_t i = 0; i < frames; i++) {
        stereo[2 * i] = (int16_t)lrintf(amplitude * 32767.0f * sinf(6.2831853f * hz * (float)i / 48000.0f));
        stereo[2 * i + 1] = 0;
    }
}

static void test_decimate(void)
{
    enum { FRAMES = 6 * APP_PITCH_WINDOW, BLOCK = 480 };
    static int16_t stereo[2 * FRAMES];
    float window[APP_PITCH_WINDOW];
    make_stereo_sine(stereo, FRAMES, 110.0f, 0.5f);
    app_pitch_t *fresh = app_pitch_create();
    CHECK(fresh != NULL);
    for (size_t at = 0; at < FRAMES; at += BLOCK) {
        size_t n = FRAMES - at < BLOCK ? FRAMES - at : BLOCK;
        app_pitch_decimate(fresh, stereo + 2 * at, n, window + at / 6);
    }
    float hz = 0.0f;
    CHECK(app_pitch_detect(fresh, window, &hz));
    float err = fabsf(cents_between(hz, 110.0f));
    printf("test_decimate: error %.2f cents (limit 3)\n", err);
    CHECK(err <= 3.0f);
    app_pitch_destroy(fresh);
}

static void test_decimate_rejects_alias(void)
{
    enum { FRAMES = 6 * APP_PITCH_WINDOW, BLOCK = 480 };
    static int16_t stereo[2 * FRAMES];
    float window[APP_PITCH_WINDOW];
    make_stereo_sine(stereo, FRAMES, 7900.0f, 0.5f);
    app_pitch_t *fresh = app_pitch_create();
    CHECK(fresh != NULL);
    for (size_t at = 0; at < FRAMES; at += BLOCK) {
        size_t n = FRAMES - at < BLOCK ? FRAMES - at : BLOCK;
        app_pitch_decimate(fresh, stereo + 2 * at, n, window + at / 6);
    }
    float sum = 0.0f;
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        sum += window[i] * window[i];
    }
    float rms = sqrtf(sum / APP_PITCH_WINDOW);
    printf("test_decimate_rejects_alias: output RMS %.5f (limit 0.005)\n", rms);
    CHECK(rms < 0.005f);
    app_pitch_destroy(fresh);
}

static void test_destroy_null(void)
{
    app_pitch_destroy(NULL);
}

int main(void)
{
    pitch = app_pitch_create();
    CHECK(pitch != NULL);
    test_all_strings_typical_mic();
    test_all_strings_weak_bass();
    test_highest_note();
    test_clipped_pluck();
    test_silence();
    test_noise();
    test_quiet_hum();
    test_levels_before_detect();
    test_levels_loud_pluck();
    test_levels_quiet_window();
    test_levels_noise();
    test_decimate();
    test_decimate_rejects_alias();
    test_destroy_null();
    app_pitch_destroy(pitch);
    puts("test_pitch: all passed");
    return 0;
}
