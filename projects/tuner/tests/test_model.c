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
static tuner_view_t feed(tuner_model_t *m, float hz, int times)
{
    tuner_view_t view = {0};
    for (int i = 0; i < times; i++) {
        view = tuner_model_update(m, true, hz);
    }
    return view;
}

/** Feed `times` missed updates and return the last view. */
static tuner_view_t miss(tuner_model_t *m, int times)
{
    tuner_view_t view = {0};
    for (int i = 0; i < times; i++) {
        view = tuner_model_update(m, false, 0.0f);
    }
    return view;
}

/** Fresh model, the same reading three times, last view. */
static tuner_view_t settle(float hz)
{
    tuner_model_t m;
    tuner_model_init(&m);
    return feed(&m, hz, 3);
}

/** True when `v` shows note `name` in octave `octave`, in tune. */
static bool shows(tuner_view_t v, const char *name, int octave)
{
    return v.has_note && strcmp(v.note, name) == 0 && v.octave == octave && v.hint == TUNER_HINT_IN_TUNE;
}

static void test_in_tune(void)
{
    tuner_view_t v = settle(110.0f);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.octave == 2 && v.cents == 0);
    CHECK(v.hint == TUNER_HINT_IN_TUNE);
}

static void test_flat(void)
{
    tuner_view_t v = settle(109.24f);
    CHECK(strcmp(v.note, "A") == 0 && v.octave == 2 && v.cents == -12 && v.hint == TUNER_HINT_UP);
}

static void test_sharp(void)
{
    tuner_view_t v = settle(110.77f);
    CHECK(strcmp(v.note, "A") == 0 && v.octave == 2 && v.cents == 12 && v.hint == TUNER_HINT_DOWN);
}

static void test_edges(void)
{
    CHECK(settle(detune(110.0f, 3.0f)).hint == TUNER_HINT_IN_TUNE);
    CHECK(settle(detune(110.0f, 4.0f)).hint == TUNER_HINT_DOWN);
    CHECK(settle(detune(110.0f, -3.0f)).hint == TUNER_HINT_IN_TUNE);
    CHECK(settle(detune(110.0f, -4.0f)).hint == TUNER_HINT_UP);
}

static void test_sharp_names(void)
{
    tuner_view_t v = settle(92.499f);
    CHECK(strcmp(v.note, "F#") == 0 && v.octave == 2);
}

/** Every open string of a standard six-string guitar: E2 A2 D3 G3 B3 E4. */
static void test_guitar_octaves(void)
{
    CHECK(shows(settle(82.407f), "E", 2));
    CHECK(shows(settle(110.0f), "A", 2));
    CHECK(shows(settle(146.832f), "D", 3));
    CHECK(shows(settle(195.998f), "G", 3));
    CHECK(shows(settle(246.942f), "B", 3));
    CHECK(shows(settle(329.628f), "E", 4));
}

/** Every open string of a standard four-string bass: E1 A1 D2 G2. */
static void test_bass_octaves(void)
{
    CHECK(shows(settle(41.203f), "E", 1));
    CHECK(shows(settle(55.0f), "A", 1));
    CHECK(shows(settle(73.416f), "D", 2));
    CHECK(shows(settle(97.999f), "G", 2));
}

/** The octave number changes between B and C, not between G# and A. */
static void test_b_to_c_boundary(void)
{
    tuner_view_t b3 = settle(247.0f);
    CHECK(strcmp(b3.note, "B") == 0 && b3.octave == 3);
    tuner_view_t c4 = settle(262.0f);
    CHECK(strcmp(c4.note, "C") == 0 && c4.octave == 4);
    /* 20 cents flat of C4 rounds to C4, so it reads octave 4, not 3. */
    tuner_view_t flat_c4 = settle(detune(261.626f, -20.0f));
    CHECK(strcmp(flat_c4.note, "C") == 0 && flat_c4.octave == 4 && flat_c4.cents == -20);
    /* 20 cents sharp of B3 is still B3. */
    tuner_view_t sharp_b3 = settle(detune(246.942f, 20.0f));
    CHECK(strcmp(sharp_b3.note, "B") == 0 && sharp_b3.octave == 3 && sharp_b3.cents == 20);
    /* The same boundary at the bottom of the range: B0 and C1. */
    CHECK(shows(settle(30.868f), "B", 0));
    CHECK(shows(settle(32.703f), "C", 1));
}

/** The ends of the detection range, 27 Hz (A0) to about 1230 Hz (D#6 about 20 cents flat). */
static void test_range_ends(void)
{
    CHECK(shows(settle(27.5f), "A", 0));
    tuner_view_t top = settle(1230.0f);
    CHECK(strcmp(top.note, "D#") == 0 && top.octave == 6 && top.cents == -20 && top.hint == TUNER_HINT_UP);
}

static void test_silence(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, 110.0f, 3);
    tuner_view_t v = miss(&m, 4);
    CHECK(!v.has_note && v.octave == -1 && v.hint == TUNER_HINT_NONE && v.note[0] == '\0' && v.cents == 0);
}

static void test_brief_gap(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, 110.0f, 3);
    CHECK(miss(&m, 1).has_note);
}

static void test_one_outlier(void)
{
    const float seq[] = {110.0f, 110.0f, 110.0f, 220.0f, 110.0f};
    tuner_model_t m;
    tuner_model_init(&m);
    for (int i = 0; i < 5; i++) {
        tuner_view_t v = tuner_model_update(&m, true, seq[i]);
        if (i >= 2) {
            CHECK(strcmp(v.note, "A") == 0 && v.octave == 2);
        }
    }
}

/** The median ignores one reading an octave high or low in any position of the window. */
static void test_octave_outlier_each_position(void)
{
    const float seq[][3] = {{220.0f, 110.0f, 110.0f}, {110.0f, 220.0f, 110.0f}, {110.0f, 110.0f, 220.0f},
                            {55.0f, 110.0f, 110.0f},  {110.0f, 55.0f, 110.0f},  {110.0f, 110.0f, 55.0f}};
    for (size_t s = 0; s < sizeof seq / sizeof seq[0]; s++) {
        tuner_model_t m;
        tuner_model_init(&m);
        tuner_view_t v = {0};
        for (int i = 0; i < 3; i++) {
            v = tuner_model_update(&m, true, seq[s][i]);
        }
        CHECK(strcmp(v.note, "A") == 0 && v.octave == 2);
    }
}

static void test_vibrates_once(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 10; i++) {
        buzzes += tuner_model_update(&m, true, 110.0f).vibrate;
    }
    CHECK(buzzes == 1);
}

static void test_edge_jitter(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, 110.0f, 3);
    for (int i = 0; i < 20; i++) {
        float cents = i % 2 == 0 ? 2.0f : 4.0f;
        CHECK(!tuner_model_update(&m, true, detune(110.0f, cents)).vibrate);
    }
}

static void test_vibrates_again(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, 110.0f).vibrate;
    }
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, detune(110.0f, 20.0f)).vibrate;
    }
    CHECK(buzzes == 1);
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, 110.0f).vibrate;
    }
    CHECK(buzzes == 2);
}

static void test_vibrates_on_new_note(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, 110.0f).vibrate;
    }
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, 146.832f).vibrate;
    }
    CHECK(buzzes == 2);
}

/** The same letter an octave higher is a new note and vibrates again. */
static void test_vibrates_on_new_octave(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = 0;
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, 110.0f).vibrate;
    }
    for (int i = 0; i < 3; i++) {
        buzzes += tuner_model_update(&m, true, 220.0f).vibrate;
    }
    CHECK(buzzes == 2);
}

/** Feed the same reading `times` times and return how many updates vibrated. */
static int buzzes_of(tuner_model_t *m, float hz, int times)
{
    int buzzes = 0;
    for (int i = 0; i < times; i++) {
        buzzes += tuner_model_update(m, true, hz).vibrate;
    }
    return buzzes;
}

static void test_silence_does_not_rearm(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    int buzzes = buzzes_of(&m, 110.0f, 3);
    miss(&m, 4);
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
        miss(&m, 4);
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
    miss(&m, 4);
    buzzes += buzzes_of(&m, 146.832f, 3);
    CHECK(buzzes == 2);
}

/** During a short gap the view repeats the last note and octave, and never vibrates. */
static void test_gap_view(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, 110.0f, 3);
    tuner_view_t v = miss(&m, 1);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.octave == 2 && v.cents == 0 && !v.vibrate);
}

static void test_three_misses_keep_note(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    feed(&m, 110.0f, 3);
    tuner_view_t v = miss(&m, 3);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.octave == 2);
    v = miss(&m, 1);
    CHECK(!v.has_note && v.octave == -1 && v.hint == TUNER_HINT_NONE);
    /* Further misses stay silent; the counter saturates. */
    v = miss(&m, 10);
    CHECK(!v.has_note && v.octave == -1);
}

/** Misses before any reading are silence. */
static void test_miss_from_start(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    tuner_view_t v = miss(&m, 1);
    CHECK(!v.has_note && v.octave == -1 && !v.vibrate);
}

/** A detection with an unusable frequency (zero, negative, NaN, infinite) counts as a miss. */
static void test_invalid_frequency_is_miss(void)
{
    const float bad[] = {0.0f, -110.0f, NAN, INFINITY};
    for (size_t b = 0; b < sizeof bad / sizeof bad[0]; b++) {
        tuner_model_t m;
        tuner_model_init(&m);
        CHECK(!tuner_model_update(&m, true, bad[b]).has_note);
        feed(&m, 110.0f, 3);
        tuner_view_t v = feed(&m, bad[b], 3);
        CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.cents == 0);
        CHECK(!feed(&m, bad[b], 1).has_note);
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
        CHECK(feed(&m, detune(110.0f, 6.0f * side[s]), 3).cents == (int)(6.0f * side[s]));
        CHECK(buzzes_of(&m, 110.0f, 3) == 0);
        CHECK(feed(&m, detune(110.0f, 7.0f * side[s]), 3).cents == (int)(7.0f * side[s]));
        CHECK(buzzes_of(&m, 110.0f, 3) == 1);
    }
}

static void test_first_reading(void)
{
    tuner_model_t m;
    tuner_model_init(&m);
    tuner_view_t v = tuner_model_update(&m, true, 110.0f);
    CHECK(v.has_note && strcmp(v.note, "A") == 0 && v.octave == 2 && v.hint == TUNER_HINT_IN_TUNE);
    CHECK(!v.vibrate);
}

static void test_halfway(void)
{
    tuner_view_t v = settle(detune(110.0f, 50.0f));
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
    test_guitar_octaves();
    test_bass_octaves();
    test_b_to_c_boundary();
    test_range_ends();
    test_silence();
    test_brief_gap();
    test_one_outlier();
    test_octave_outlier_each_position();
    test_vibrates_once();
    test_edge_jitter();
    test_vibrates_again();
    test_vibrates_on_new_note();
    test_vibrates_on_new_octave();
    test_silence_does_not_rearm();
    test_stray_after_silence();
    test_new_note_after_silence();
    test_gap_view();
    test_halfway();
    test_three_misses_keep_note();
    test_miss_from_start();
    test_invalid_frequency_is_miss();
    test_rearm_boundary();
    test_first_reading();
    puts("test_model: all passed");
    return 0;
}
