// SPDX-License-Identifier: Apache-2.0
// Unit tests for tuner_screen. Run with: make -C projects/tuner/tests

#include "check.h"
#include "tuner_screen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/** A view with a note, as tuner_model_update() returns it. */
static tuner_view_t note_view(const char *name, int octave, int cents, tuner_hint_t hint)
{
    tuner_view_t view = {.has_note = true, .octave = octave, .cents = cents, .hint = hint};
    strcpy(view.note, name);
    return view;
}

/** Pack and unpack in one step. */
static tuner_screen_t roundtrip(tuner_view_t view)
{
    return tuner_screen_unpack(tuner_screen_pack(&view));
}

/** True when every text field of `s` is the silence text and the rest is neutral. */
static bool is_silence(tuner_screen_t s)
{
    return !s.has_note && s.color == TUNER_SCREEN_COLOR_IDLE && s.hint == TUNER_HINT_NONE && strcmp(s.note, " ") == 0 &&
           strcmp(s.octave, " ") == 0 && strcmp(s.cents, " ") == 0 && s.marker_x == TUNER_SCREEN_MARKER_X_CENTER &&
           s.note_x == TUNER_SCREEN_NOTE_X_IDLE && s.octave_x == TUNER_SCREEN_OCTAVE_X_IDLE;
}

/** WCAG relative luminance of a 0xRRGGBB color. */
static double luminance(uint32_t rgb)
{
    double sum = 0.0;
    const double weight[3] = {0.2126, 0.7152, 0.0722};
    for (int i = 0; i < 3; i++) {
        const double c = (double)(rgb >> (16 - 8 * i) & 0xFFu) / 255.0;
        sum += weight[i] * (c <= 0.03928 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4));
    }
    return sum;
}

/** WCAG contrast ratio of a color against the screen background #0E1116. */
static double contrast(uint32_t rgb)
{
    return (luminance(rgb) + 0.05) / (luminance(0x0E1116) + 0.05);
}

static void test_pack_is_never_zero(void)
{
    tuner_view_t silence = {.octave = -1};
    CHECK(tuner_screen_pack(&silence) == TUNER_SCREEN_FRESH);
    tuner_view_t a2 = note_view("A", 2, 0, TUNER_HINT_IN_TUNE);
    CHECK((tuner_screen_pack(&a2) & TUNER_SCREEN_FRESH) != 0);
}

static void test_silence(void)
{
    tuner_view_t silence = {.octave = -1};
    CHECK(is_silence(roundtrip(silence)));
    CHECK(is_silence(tuner_screen_unpack(TUNER_SCREEN_FRESH)));
    /* A word that tuner_screen_pack() never makes, with a letter past 'G', still draws silence. */
    CHECK(is_silence(tuner_screen_unpack(TUNER_SCREEN_FRESH | 'H')));
}

/** A note field that is not a letter A..G draws as silence rather than garbage. */
static void test_bad_letter_is_silence(void)
{
    CHECK(is_silence(roundtrip(note_view("H", 2, 0, TUNER_HINT_IN_TUNE))));
    CHECK(is_silence(roundtrip(note_view("", 2, 0, TUNER_HINT_IN_TUNE))));
    CHECK(is_silence(roundtrip(note_view("@", 2, 0, TUNER_HINT_IN_TUNE))));
}

static void test_in_tune(void)
{
    tuner_screen_t s = roundtrip(note_view("A", 2, 0, TUNER_HINT_IN_TUNE));
    CHECK(s.has_note && s.color == TUNER_SCREEN_COLOR_IN_TUNE && s.hint == TUNER_HINT_IN_TUNE);
    CHECK(strcmp(s.note, "A") == 0 && strcmp(s.octave, "2") == 0);
    CHECK(strcmp(s.cents, "0 cents") == 0 && s.marker_x == 232);
}

static void test_flat(void)
{
    tuner_screen_t s = roundtrip(note_view("A", 2, -12, TUNER_HINT_UP));
    CHECK(s.has_note && s.color == TUNER_SCREEN_COLOR_NEAR && s.hint == TUNER_HINT_UP);
    CHECK(strcmp(s.cents, "-12 cents") == 0 && s.marker_x == 184);
}

static void test_sharp(void)
{
    tuner_screen_t s = roundtrip(note_view("A", 2, 12, TUNER_HINT_DOWN));
    CHECK(s.hint == TUNER_HINT_DOWN && s.color == TUNER_SCREEN_COLOR_NEAR);
    CHECK(strcmp(s.cents, "+12 cents") == 0 && s.marker_x == 280);
}

/** Small offsets inside the in-tune window keep their sign in the text. */
static void test_in_tune_with_offset(void)
{
    tuner_screen_t s = roundtrip(note_view("E", 4, -2, TUNER_HINT_IN_TUNE));
    CHECK(s.color == TUNER_SCREEN_COLOR_IN_TUNE && strcmp(s.cents, "-2 cents") == 0 && s.marker_x == 224);
}

/** Green within 3 cents, yellow from 4 to 25, red from 26 on, the same on both sides. */
static void test_color_boundaries(void)
{
    const int side[] = {1, -1};
    for (int i = 0; i < 2; i++) {
        CHECK(tuner_screen_color(0) == TUNER_SCREEN_COLOR_IN_TUNE);
        CHECK(tuner_screen_color(3 * side[i]) == TUNER_SCREEN_COLOR_IN_TUNE);
        CHECK(tuner_screen_color(4 * side[i]) == TUNER_SCREEN_COLOR_NEAR);
        CHECK(tuner_screen_color(25 * side[i]) == TUNER_SCREEN_COLOR_NEAR);
        CHECK(tuner_screen_color(26 * side[i]) == TUNER_SCREEN_COLOR_FAR);
        CHECK(tuner_screen_color(50 * side[i]) == TUNER_SCREEN_COLOR_FAR);
        CHECK(tuner_screen_color(1000 * side[i]) == TUNER_SCREEN_COLOR_FAR);
    }
    /* Unpacking takes the color from the cents, and the hint label shares it. */
    CHECK(roundtrip(note_view("A", 2, 40, TUNER_HINT_DOWN)).color == TUNER_SCREEN_COLOR_FAR);
    CHECK(roundtrip(note_view("A", 2, -26, TUNER_HINT_UP)).color == TUNER_SCREEN_COLOR_FAR);
    CHECK(roundtrip(note_view("A", 2, 25, TUNER_HINT_DOWN)).color == TUNER_SCREEN_COLOR_NEAR);
}

/** Every color the screen logic chooses reads on the dark background: WCAG contrast at least 4.5:1. */
static void test_color_contrast(void)
{
    CHECK(contrast(TUNER_SCREEN_COLOR_IN_TUNE) >= 4.5);
    CHECK(contrast(TUNER_SCREEN_COLOR_NEAR) >= 4.5);
    CHECK(contrast(TUNER_SCREEN_COLOR_FAR) >= 4.5);
    CHECK(contrast(TUNER_SCREEN_COLOR_IDLE) >= 4.5);
    CHECK(TUNER_SCREEN_COLOR_NEAR != TUNER_SCREEN_COLOR_FAR && TUNER_SCREEN_COLOR_NEAR != TUNER_SCREEN_COLOR_IN_TUNE);
}

/*
 * Ink extents in px of DejaVu Sans Bold as drawn, for the placement checks below:
 * 120 px A 0..93, E 11..74, F 11..72 (advance 82), # 8..93; 52 px digit 1 5..33, 2 4..32, 3 3..33.
 * Gap 8 px; the group's ink is centered on x = 240.
 */
static void test_placement_one_letter(void)
{
    /* A2: note ink 93, digit ink 28, group 129 px from x 175. */
    tuner_screen_t a2 = roundtrip(note_view("A", 2, 0, TUNER_HINT_IN_TUNE));
    CHECK(a2.note_x == 175 && a2.octave_x == 272);
    /* E1: note ink 63, digit ink 28, group 99 px from x 190. */
    tuner_screen_t e1 = roundtrip(note_view("E", 1, 8, TUNER_HINT_DOWN));
    CHECK(e1.note_x == 179 && e1.octave_x == 256);
}

static void test_placement_two_characters(void)
{
    /* F#3: note ink 82 + 93 - 11 = 164, digit ink 30, group 202 px from x 139. */
    tuner_screen_t f3 = roundtrip(note_view("F#", 3, -5, TUNER_HINT_UP));
    CHECK(f3.note_x == 128 && f3.octave_x == 308);
}

/** Every note and digit fits its label box: note 0..270, octave 0..432 (ui/main.json). */
static void test_placement_in_bounds(void)
{
    const char *const names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        for (int octave = 0; octave <= 9; octave++) {
            tuner_screen_t s = roundtrip(note_view(names[i], octave, 0, TUNER_HINT_IN_TUNE));
            CHECK(s.note_x >= 0 && s.note_x <= 270);
            CHECK(s.octave_x > s.note_x && s.octave_x <= 432);
        }
    }
}

/** Raw words that tuner_screen_pack() never makes still unpack within range (octave at bit 17, cents at bit 8). */
static void test_unpack_clamps_raw_fields(void)
{
    for (uint32_t octave = 10; octave <= 15; octave++) {
        tuner_screen_t s = tuner_screen_unpack(TUNER_SCREEN_FRESH | 'A' | octave << 17);
        CHECK(s.has_note && strcmp(s.octave, "9") == 0);
    }
    /* Cents field 101..127 reads as above +50 and is clamped to +50. */
    for (uint32_t field = 101; field <= 127; field++) {
        tuner_screen_t s = tuner_screen_unpack(TUNER_SCREEN_FRESH | 'A' | field << 8);
        CHECK(strcmp(s.cents, "+50 cents") == 0 && s.marker_x == TUNER_SCREEN_MARKER_X_MAX);
        CHECK(s.color == TUNER_SCREEN_COLOR_FAR);
    }
}

static void test_sharp_note_and_octaves(void)
{
    tuner_screen_t s = roundtrip(note_view("F#", 2, 0, TUNER_HINT_IN_TUNE));
    CHECK(strcmp(s.note, "F#") == 0 && strcmp(s.octave, "2") == 0);
    const char *const names[] = {"C", "D", "E", "F", "G", "A", "B", "C#", "D#", "G#", "A#"};
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        for (int octave = 0; octave <= 9; octave++) {
            s = roundtrip(note_view(names[i], octave, 0, TUNER_HINT_IN_TUNE));
            CHECK(strcmp(s.note, names[i]) == 0 && s.octave[0] == '0' + octave && s.octave[1] == '\0');
        }
    }
}

/** An octave outside one digit is clamped, so the label always holds one digit. */
static void test_octave_clamped(void)
{
    CHECK(strcmp(roundtrip(note_view("B", -1, 0, TUNER_HINT_IN_TUNE)).octave, "0") == 0);
    CHECK(strcmp(roundtrip(note_view("C", 12, 0, TUNER_HINT_IN_TUNE)).octave, "9") == 0);
}

static void test_cents_clamped(void)
{
    tuner_screen_t low = roundtrip(note_view("A", 2, -80, TUNER_HINT_UP));
    CHECK(strcmp(low.cents, "-50 cents") == 0 && low.marker_x == TUNER_SCREEN_MARKER_X_MIN);
    tuner_screen_t high = roundtrip(note_view("A", 2, 80, TUNER_HINT_DOWN));
    CHECK(strcmp(high.cents, "+50 cents") == 0 && high.marker_x == TUNER_SCREEN_MARKER_X_MAX);
}

static void test_marker_x(void)
{
    CHECK(tuner_screen_marker_x(-50) == 32);
    CHECK(tuner_screen_marker_x(0) == 232);
    CHECK(tuner_screen_marker_x(50) == 432);
    CHECK(tuner_screen_marker_x(1) == 236);
    CHECK(tuner_screen_marker_x(-1000) == TUNER_SCREEN_MARKER_X_MIN);
    CHECK(tuner_screen_marker_x(1000) == TUNER_SCREEN_MARKER_X_MAX);
}

static void test_hint_text(void)
{
    CHECK(strcmp(tuner_screen_hint_text(TUNER_HINT_NONE), "Play a string") == 0);
    CHECK(strcmp(tuner_screen_hint_text(TUNER_HINT_UP), "TUNE UP") == 0);
    CHECK(strcmp(tuner_screen_hint_text(TUNER_HINT_DOWN), "TUNE DOWN") == 0);
    CHECK(strcmp(tuner_screen_hint_text(TUNER_HINT_IN_TUNE), "IN TUNE") == 0);
    CHECK(strcmp(tuner_screen_hint_text((tuner_hint_t)7), "Play a string") == 0);
    CHECK(strcmp(tuner_screen_hint_text((tuner_hint_t)-1), "Play a string") == 0);
}

/** `vibrate` is not the screen's job: it does not change the packed word. */
static void test_vibrate_ignored(void)
{
    tuner_view_t a = note_view("A", 2, 0, TUNER_HINT_IN_TUNE);
    tuner_view_t b = a;
    b.vibrate = true;
    CHECK(tuner_screen_pack(&a) == tuner_screen_pack(&b));
}

/** Different notes, octaves, offsets and hints pack to different words. */
static void test_fields_are_distinct(void)
{
    tuner_view_t base = note_view("A", 2, 0, TUNER_HINT_IN_TUNE);
    const uint32_t word = tuner_screen_pack(&base);
    tuner_view_t v = note_view("A", 3, 0, TUNER_HINT_IN_TUNE);
    CHECK(tuner_screen_pack(&v) != word);
    v = note_view("A#", 2, 0, TUNER_HINT_IN_TUNE);
    CHECK(tuner_screen_pack(&v) != word);
    v = note_view("A", 2, 1, TUNER_HINT_IN_TUNE);
    CHECK(tuner_screen_pack(&v) != word);
    v = note_view("A", 2, 0, TUNER_HINT_UP);
    CHECK(tuner_screen_pack(&v) != word);
}

int main(void)
{
    test_pack_is_never_zero();
    test_silence();
    test_bad_letter_is_silence();
    test_in_tune();
    test_flat();
    test_sharp();
    test_in_tune_with_offset();
    test_color_boundaries();
    test_color_contrast();
    test_placement_one_letter();
    test_placement_two_characters();
    test_placement_in_bounds();
    test_unpack_clamps_raw_fields();
    test_sharp_note_and_octaves();
    test_octave_clamped();
    test_cents_clamped();
    test_marker_x();
    test_hint_text();
    test_vibrate_ignored();
    test_fields_are_distinct();
    puts("test_screen: all passed");
    return 0;
}
