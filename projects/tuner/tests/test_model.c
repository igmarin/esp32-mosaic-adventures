// SPDX-License-Identifier: Apache-2.0
// Unit tests for tuner_model. Run with: make -C projects/tuner/tests

#include "check.h"
#include "tuner_model.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/** Frequency `cents` away from `hz`, in Hz. */
static float detune(float hz, float cents)
{
    return hz * powf(2.0f, cents / 1200.0f);
}

/** Feed the same reading `times` times and return the last view. */
static tuner_view_t feed(tuner_model_t *m, tuner_instrument_t instrument, float hz, int times)
{
    tuner_view_t view = {0};
    for (int i = 0; i < times; i++) {
        view = tuner_model_update(m, instrument, true, hz);
    }
    return view;
}

/** Feed `times` missed updates and return the last view. */
static tuner_view_t miss(tuner_model_t *m, tuner_instrument_t instrument, int times)
{
    tuner_view_t view = {0};
    for (int i = 0; i < times; i++) {
        view = tuner_model_update(m, instrument, false, 0.0f);
    }
    return view;
}

/** Fresh model, the same reading three times, last view. */
static tuner_view_t settle(tuner_instrument_t instrument, float hz)
{
    tuner_model_t m;
    tuner_model_init(&m);
    return feed(&m, instrument, hz, 3);
}

static void test_in_tune(void)
{
    tuner_view_t v = settle(TUNER_GUITAR, 110.0f);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.cents == 0);
    CHECK(v.hint == TUNER_HINT_IN_TUNE && v.string_index == 1);
}

static void test_flat(void)
{
    tuner_view_t v = settle(TUNER_GUITAR, 109.24f);
    CHECK(strcmp(v.note, "A") == 0 && v.cents == -12 && v.hint == TUNER_HINT_UP);
}

static void test_sharp(void)
{
    tuner_view_t v = settle(TUNER_GUITAR, 110.77f);
    CHECK(strcmp(v.note, "A") == 0 && v.cents == 12 && v.hint == TUNER_HINT_DOWN);
}

static void test_edges(void)
{
    CHECK(settle(TUNER_GUITAR, detune(110.0f, 3.0f)).hint == TUNER_HINT_IN_TUNE);
    CHECK(settle(TUNER_GUITAR, detune(110.0f, 4.0f)).hint == TUNER_HINT_DOWN);
    CHECK(settle(TUNER_GUITAR, detune(110.0f, -4.0f)).hint == TUNER_HINT_UP);
}

static void test_sharp_names(void)
{
    CHECK(strcmp(settle(TUNER_GUITAR, 92.499f).note, "F#") == 0);
}

static void test_both_e_strings(void)
{
    CHECK(settle(TUNER_GUITAR, 82.407f).string_index == 0);
    CHECK(settle(TUNER_GUITAR, 329.628f).string_index == 5);
}

static void test_bass_strings(void)
{
    const float hz[] = {41.203f, 55.0f, 73.416f, 97.999f};
    for (int i = 0; i < 4; i++) {
        CHECK(settle(TUNER_BASS, hz[i]).string_index == i);
    }
}

static void test_low_b_on_bass(void)
{
    tuner_view_t v = settle(TUNER_BASS, 30.868f);
    CHECK(strcmp(v.note, "B") == 0 && v.string_index == 0);
}

static void test_switch_mid_note(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    CHECK(feed(&m, TUNER_GUITAR, 110.0f, 3).string_index == 1);
    CHECK(feed(&m, TUNER_BASS, 97.999f, 3).string_index == 3);
}

static void test_silence(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, TUNER_GUITAR, 110.0f, 3);
    tuner_view_t v = miss(&m, TUNER_GUITAR, 4);
    CHECK(!v.has_note && v.string_index == -1 && v.hint == TUNER_HINT_NONE);
}

static void test_brief_gap(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, TUNER_GUITAR, 110.0f, 3);
    CHECK(miss(&m, TUNER_GUITAR, 1).has_note);
}

static void test_one_outlier(void)
{
    const float seq[] = {110.0f, 110.0f, 110.0f, 220.0f, 110.0f};
    tuner_model_t m;
    tuner_model_init(&m);
    for (int i = 0; i < 5; i++) {
        tuner_view_t v = tuner_model_update(&m, TUNER_GUITAR, true, seq[i]);
        if (i >= 2) {
            CHECK(strcmp(v.note, "A") == 0 && v.string_index == 1);
        }
    }
}

static void test_vibrates_once(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 10; i++) {
        buzzes += tuner_model_update(&m, TUNER_GUITAR, true, 110.0f).vibrate;
    }
    CHECK(buzzes == 1);
}

static void test_edge_jitter(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, TUNER_GUITAR, 110.0f, 3);
    for (int i = 0; i < 20; i++) {
        float cents = i % 2 == 0 ? 2.0f : 4.0f;
        CHECK(!tuner_model_update(&m, TUNER_GUITAR, true, detune(110.0f, cents)).vibrate);
    }
}

static void test_vibrates_again(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, TUNER_GUITAR, true, 110.0f).vibrate;
    }
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, TUNER_GUITAR, true, detune(110.0f, 20.0f)).vibrate;
    }
    CHECK(buzzes == 1);
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, TUNER_GUITAR, true, 110.0f).vibrate;
    }
    CHECK(buzzes == 2);
}

static void test_vibrates_on_new_note(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, TUNER_GUITAR, true, 110.0f).vibrate;
    }
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, TUNER_GUITAR, true, 146.832f).vibrate;
    }
    CHECK(buzzes == 2);
}

/** Feed the same reading `times` times and return how many updates vibrated. */
static int buzzes_of(tuner_model_t *m, float hz, int times)
{
    int buzzes = 0;
    for (int i = 0; i < times; i++) {
        buzzes += tuner_model_update(m, TUNER_GUITAR, true, hz).vibrate;
    }
    return buzzes;
}

static void test_silence_does_not_rearm(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = buzzes_of(&m, 110.0f, 3);
    miss(&m, TUNER_GUITAR, 4);
    buzzes += buzzes_of(&m, 110.0f, 3);
    CHECK(buzzes == 1);
}

static void test_stray_after_silence(void)
{
    const float strays[] = {detune(110.0f, 20.0f), 146.832f};
    for (int s = 0; s < 2; s++) {
        tuner_model_t m;
        tuner_model_init(&m);
        int buzzes = buzzes_of(&m, 110.0f, 3);
        miss(&m, TUNER_GUITAR, 4);
        buzzes += buzzes_of(&m, strays[s], 1);
        buzzes += buzzes_of(&m, 110.0f, 4);
        CHECK(buzzes == 1);
    }
}

static void test_new_note_after_silence(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = buzzes_of(&m, 110.0f, 3);
    miss(&m, TUNER_GUITAR, 4);
    buzzes += buzzes_of(&m, 146.832f, 3);
    CHECK(buzzes == 2);
}

static void test_gap_view(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    /* 110 Hz is MIDI 45: nearest guitar string 1 (A2), nearest bass string 3 (G2). */
    CHECK(feed(&m, TUNER_GUITAR, 110.0f, 3).string_index == 1);
    tuner_view_t v = miss(&m, TUNER_BASS, 1);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && !v.vibrate);
    CHECK(v.string_index == 3);
}

static void test_three_misses_keep_note(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, TUNER_GUITAR, 110.0f, 3);
    tuner_view_t v = miss(&m, TUNER_GUITAR, 3);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.string_index == 1);
    v = miss(&m, TUNER_GUITAR, 1);
    CHECK(!v.has_note && v.string_index == -1 && v.hint == TUNER_HINT_NONE);
}

/** A detection with an unusable frequency (zero, negative, NaN, infinite) counts as a miss. */
static void test_invalid_frequency_is_miss(void)
{
    const float bad[] = {0.0f, -110.0f, NAN, INFINITY};
    for (size_t b = 0; b < sizeof bad / sizeof bad[0]; b++) {
        tuner_model_t m;
        tuner_model_init(&m);
        CHECK(!tuner_model_update(&m, TUNER_GUITAR, true, bad[b]).has_note);
        feed(&m, TUNER_GUITAR, 110.0f, 3);
        tuner_view_t v = feed(&m, TUNER_GUITAR, bad[b], 3);
        CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.cents == 0);
        CHECK(!feed(&m, TUNER_GUITAR, bad[b], 1).has_note);
    }
}

/** Re-arm needs the offset to pass 6 cents: 6 does not, 7 does, on either side. */
static void test_rearm_boundary(void)
{
    const float side[] = {1.0f, -1.0f};
    for (int s = 0; s < 2; s++) {
        tuner_model_t m;
        tuner_model_init(&m);
        CHECK(buzzes_of(&m, 110.0f, 3) == 1);
        CHECK(feed(&m, TUNER_GUITAR, detune(110.0f, 6.0f * side[s]), 3).cents == (int)(6.0f * side[s]));
        CHECK(buzzes_of(&m, 110.0f, 3) == 0);
        CHECK(feed(&m, TUNER_GUITAR, detune(110.0f, 7.0f * side[s]), 3).cents == (int)(7.0f * side[s]));
        CHECK(buzzes_of(&m, 110.0f, 3) == 1);
    }
}

static void test_first_reading(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    tuner_view_t v = tuner_model_update(&m, TUNER_GUITAR, true, 110.0f);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.hint == TUNER_HINT_IN_TUNE);
    CHECK(!v.vibrate);
}

static void test_halfway(void)
{
    tuner_view_t v = settle(TUNER_GUITAR, detune(110.0f, 50.0f));
    CHECK(v.cents >= -50 && v.cents <= 50);
    CHECK((v.cents > 0 && v.hint == TUNER_HINT_DOWN) || (v.cents < 0 && v.hint == TUNER_HINT_UP));
}

int main(void)
{
    test_in_tune();
    test_flat();
    test_sharp();
    test_edges();
    test_sharp_names();
    test_both_e_strings();
    test_bass_strings();
    test_low_b_on_bass();
    test_switch_mid_note();
    test_silence();
    test_brief_gap();
    test_one_outlier();
    test_vibrates_once();
    test_edge_jitter();
    test_vibrates_again();
    test_vibrates_on_new_note();
    test_silence_does_not_rearm();
    test_stray_after_silence();
    test_new_note_after_silence();
    test_gap_view();
    test_halfway();
    test_three_misses_keep_note();
    test_invalid_frequency_is_miss();
    test_rearm_boundary();
    test_first_reading();
    puts("test_model: all passed");
    return 0;
}
