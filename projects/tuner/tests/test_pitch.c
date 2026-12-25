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
    /* Covers only the level threshold; the low-frequency gate is covered by test_room_hum_rejected().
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

/**
 * Fill a window with a sine of RMS `sine_rms` at `hz` plus white noise of RMS `noise_rms`.
 * The phase is computed in double so the samples are the same with every C library.
 */
static void noisy_sine(float *window, float hz, float sine_rms, float noise_rms, unsigned seed)
{
    white_noise(window, APP_PITCH_WINDOW, noise_rms, seed);
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        window[i] += (float)(sine_rms * sqrt(2.0) * sin(6.283185307179586 * hz * (double)i / APP_PITCH_RATE_HZ));
    }
}

/**
 * Room bursts measured on the board read 51-59 Hz at RMS 0.006-0.034 with clarity 0.81-0.92. Below
 * 70 Hz a reading needs RMS 0.012 and clarity 0.90, so a quiet, unclear low tone is not a note.
 */
static void test_room_hum_rejected(void)
{
    static const float HZ[] = {50.0f, 53.0f};
    static const float RMS[] = {0.005f, 0.010f};
    float window[APP_PITCH_WINDOW];
    unsigned seed = 41;
    for (size_t f = 0; f < 2; f++) {
        for (size_t r = 0; r < 2; r++) {
            float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
            /* Noise at 0.4 times the sine RMS puts the first-pass clarity near 0.85. */
            noisy_sine(window, HZ[f], RMS[r], 0.4f * RMS[r], seed++);
            const bool found = app_pitch_detect(pitch, window, &hz);
            app_pitch_levels(pitch, &rms, &clarity);
            printf("test_room_hum_rejected: %.0f Hz, RMS %.4f, clarity %.3f\n", HZ[f], rms, clarity);
            CHECK(clarity >= 0.82f && clarity <= 0.88f);
            CHECK(!found);
        }
    }
}

/** A clean low tone below the low-frequency level is not a note, however clear. */
static void test_quiet_clean_low_tone_rejected(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
    noisy_sine(window, 53.0f, 0.008f, 0.0f, 1);
    const bool found = app_pitch_detect(pitch, window, &hz);
    app_pitch_levels(pitch, &rms, &clarity);
    printf("test_quiet_clean_low_tone_rejected: RMS %.4f, clarity %.3f\n", rms, clarity);
    CHECK(clarity >= 0.9f);
    CHECK(!found);
}

/** A low tone loud enough but not clear is not a note: the clarity half of the rule below 70 Hz. */
static void test_unclear_low_tone_rejected(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
    noisy_sine(window, 53.0f, 0.020f, 0.4f * 0.020f, 45);
    const bool found = app_pitch_detect(pitch, window, &hz);
    app_pitch_levels(pitch, &rms, &clarity);
    printf("test_unclear_low_tone_rejected: RMS %.4f, clarity %.3f\n", rms, clarity);
    CHECK(rms >= 0.012f && rms < 0.05f);
    CHECK(clarity >= 0.82f && clarity <= 0.88f);
    CHECK(!found);
}

/** A bass E1 pluck at a level measured on the board (RMS about 0.03) is still found. */
static void test_bass_pluck_realistic_level(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
    pluck(window, APP_PITCH_WINDOW, APP_PITCH_RATE_HZ, 41.203f, 150.0f, 20.0f, 7);
    const float scale = 0.03f / window_rms(window);
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        window[i] *= scale;
    }
    CHECK(app_pitch_detect(pitch, window, &hz));
    app_pitch_levels(pitch, &rms, &clarity);
    const float err = fabsf(cents_between(hz, 41.203f));
    printf("test_bass_pluck_realistic_level: RMS %.4f, clarity %.3f, error %.2f cents (limit 3)\n", rms, clarity, err);
    CHECK(clarity > 0.9f);
    CHECK(err <= 3.0f);
}

/** The low-frequency gate must not touch notes above 70 Hz: a quiet low E (E2) is still found. */
static void test_quiet_guitar_note_above_gate(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
    pluck(window, APP_PITCH_WINDOW, APP_PITCH_RATE_HZ, 82.407f, 150.0f, 20.0f, 8);
    const float scale = 0.006f / window_rms(window);
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        window[i] *= scale;
    }
    CHECK(app_pitch_detect(pitch, window, &hz));
    app_pitch_levels(pitch, &rms, &clarity);
    const float err = fabsf(cents_between(hz, 82.407f));
    printf("test_quiet_guitar_note_above_gate: RMS %.4f, clarity %.3f, error %.2f cents (limit 3)\n", rms, clarity,
           err);
    CHECK(err <= 3.0f);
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

/** Only the left channel is analyzed: whatever is on the right never reaches the window. */
static void test_decimate_ignores_right_channel(void)
{
    enum { FRAMES = 480 };
    int16_t stereo[2 * FRAMES];
    float out[FRAMES / 6];
    for (size_t i = 0; i < FRAMES; i++) {
        stereo[2 * i] = 0;
        stereo[2 * i + 1] = 16000;
    }
    app_pitch_t *fresh = app_pitch_create();
    CHECK(fresh != NULL);
    app_pitch_decimate(fresh, stereo, FRAMES, out);
    for (size_t i = 0; i < FRAMES / 6; i++) {
        CHECK(out[i] == 0.0f);
    }
    app_pitch_destroy(fresh);
}

/**
 * Fill a window with a sine of amplitude 0.3 at `hz`. The phase is computed in double so the
 * samples are the same with every C library.
 */
static void sine_window(float *window, float hz)
{
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        window[i] = (float)(0.3 * sin(6.283185307179586 * hz * (double)i / APP_PITCH_RATE_HZ));
    }
}

/** Above the range the true period is too short to measure; the detector must say so, not report a subharmonic. */
static void test_above_range(void)
{
    static const float HZ[] = {1300.0f, 1500.0f, 2000.0f};
    float window[APP_PITCH_WINDOW];
    for (size_t k = 0; k < sizeof HZ / sizeof HZ[0]; k++) {
        float hz = 0.0f;
        sine_window(window, HZ[k]);
        if (app_pitch_detect(pitch, window, &hz)) {
            fprintf(stderr, "%.0f Hz reported as %.1f Hz\n", HZ[k], hz);
            CHECK(0);
        }
    }
}

/**
 * From 1000 Hz to the top of the range every tone is found within 3 cents; above it, up to the
 * 3 kHz cutoff of the decimation filter, nothing wrong is reported. Tones above the cutoff never
 * reach detection on the board, so they are not tested.
 */
static void test_top_of_range(void)
{
    float window[APP_PITCH_WINDOW];
    float worst = 0.0f, highest = 0.0f;
    for (float f = 1000.0f; f <= 3000.0f; f += 5.0f) {
        float hz = 0.0f;
        sine_window(window, f);
        const bool found = app_pitch_detect(pitch, window, &hz);
        /* The range ends at about 1230 Hz (see app_pitch_detect()); stay clear of the exact edge. */
        if (f <= 1225.0f && !found) {
            fprintf(stderr, "no detection at %.0f Hz\n", f);
            CHECK(0);
        }
        if (found) {
            float err = fabsf(cents_between(hz, f));
            if (err > 3.0f) {
                fprintf(stderr, "%.0f Hz reported as %.1f Hz\n", f, hz);
                CHECK(0);
            }
            worst = fmaxf(worst, err);
            highest = fmaxf(highest, f);
        }
    }
    printf("test_top_of_range: worst error %.2f cents (limit 3), highest found %.0f Hz\n", worst, highest);
}

static void test_below_range(void)
{
    float window[APP_PITCH_WINDOW];
    for (float f = 10.0f; f < 27.0f; f += 1.0f) {
        float hz = 0.0f;
        sine_window(window, f);
        CHECK(!app_pitch_detect(pitch, window, &hz));
    }
}

static void test_nan_window(void)
{
    float window[APP_PITCH_WINDOW];
    float hz = 0.0f, rms = 1.0f, clarity = 1.0f;
    sine_window(window, 110.0f);
    window[100] = NAN;
    CHECK(!app_pitch_detect(pitch, window, &hz));
    app_pitch_levels(pitch, &rms, &clarity);
    CHECK(rms == 0.0f);
    CHECK(clarity == 0.0f);
}

/** The filter history makes the block size irrelevant: 6-frame blocks equal one 3072-frame call exactly. */
static void test_decimate_block_size(void)
{
    enum { FRAMES = 3072 };
    static int16_t stereo[2 * FRAMES];
    static float whole[FRAMES / 6], pieces[FRAMES / 6];
    make_stereo_sine(stereo, FRAMES, 110.0f, 0.3f);
    app_pitch_t *a = app_pitch_create();
    app_pitch_t *b = app_pitch_create();
    CHECK(a != NULL && b != NULL);
    app_pitch_decimate(a, stereo, FRAMES, whole);
    for (size_t at = 0; at < FRAMES; at += 6) {
        app_pitch_decimate(b, stereo + 2 * at, 6, pieces + at / 6);
    }
    CHECK(memcmp(whole, pieces, sizeof whole) == 0);
    app_pitch_destroy(a);
    app_pitch_destroy(b);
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
    test_quiet_guitar_note_above_gate();
    test_bass_pluck_realistic_level();
    test_room_hum_rejected();
    test_quiet_clean_low_tone_rejected();
    test_unclear_low_tone_rejected();
    test_levels_before_detect();
    test_levels_loud_pluck();
    test_levels_quiet_window();
    test_levels_noise();
    test_decimate();
    test_decimate_rejects_alias();
    test_decimate_ignores_right_channel();
    test_destroy_null();
    test_below_range();
    test_nan_window();
    test_decimate_block_size();
    test_above_range();
    test_top_of_range();
    app_pitch_destroy(pitch);
    puts("test_pitch: all passed");
    return 0;
}
