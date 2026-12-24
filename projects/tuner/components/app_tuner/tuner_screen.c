// SPDX-License-Identifier: Apache-2.0

#include "tuner_screen.h"

#include <stdio.h>

/* Packed view. Bit 31 is TUNER_SCREEN_FRESH; a letter of 0 means silence. */
#define PACK_LETTER_SHIFT 0  /* 7 bits: note letter 'A'..'G', 0 without a note. */
#define PACK_SHARP_SHIFT 7   /* 1 bit: note has '#'. */
#define PACK_CENTS_SHIFT 8   /* 7 bits: cents + 50, 0..100. */
#define PACK_HINT_SHIFT 15   /* 2 bits: tuner_hint_t. */
#define PACK_OCTAVE_SHIFT 17 /* 4 bits: octave, 0..9. */

/** Marker pixels per cent: the scale is 400 px for 100 cents. */
#define MARKER_PX_PER_CENT 4

/** Screen width in px; the note and octave pair is centered on it. */
#define SCREEN_W 480
/** Largest offset in cents, either way, drawn in TUNER_SCREEN_COLOR_NEAR: the scale's first quarter. */
#define NEAR_CENTS 25

/**
 * Horizontal ink extents of one glyph in px, from the pen position, as drawn. The three tables
 * below come from the font; tests/test_tuner_scene.py checks them and prints new rows.
 */
typedef struct {
    int left;    /**< Left edge of the ink (xMin, rounded down). */
    int right;   /**< Right edge of the ink (xMax, rounded up). */
    int advance; /**< Pen advance to the next glyph. */
} glyph_t;

/** DejaVu Sans Bold at 120 px (the note label), letters 'A'..'G'. */
static const glyph_t LETTER[7] = {
    {0, 93, 93}, {11, 84, 91}, {5, 81, 88}, {11, 94, 100}, {11, 74, 82}, {11, 72, 82}, {5, 90, 98},
};
/** DejaVu Sans Bold at 120 px, '#'. */
static const glyph_t SHARP = {8, 93, 101};
/** DejaVu Sans Bold at 52 px (the octave label), digits '0'..'9'; all advance 36 px. */
static const glyph_t DIGIT[10] = {
    {2, 34, 36}, {5, 33, 36}, {4, 32, 36}, {3, 33, 36}, {2, 34, 36},
    {4, 33, 36}, {3, 34, 36}, {3, 33, 36}, {3, 33, 36}, {2, 33, 36},
};

/** `value` limited to lo..hi. */
static int clamp(int value, int lo, int hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

/**
 * Place the note and octave labels so their ink is centered on the screen with
 * TUNER_SCREEN_OCTAVE_GAP between them.
 *
 * @param screen Unpacked note ('A'..'G', optional '#') and octave digit; note_x and octave_x are set.
 */
static void place(tuner_screen_t *screen)
{
    const glyph_t *letter = &LETTER[screen->note[0] - 'A'];
    const glyph_t *digit = &DIGIT[screen->octave[0] - '0'];
    const int note_right = screen->note[1] == '#' ? letter->advance + SHARP.right : letter->right;
    const int note_ink = note_right - letter->left;
    const int group = note_ink + TUNER_SCREEN_OCTAVE_GAP + (digit->right - digit->left);
    const int ink_left = (SCREEN_W - group) / 2;
    screen->note_x = ink_left - letter->left;
    screen->octave_x = ink_left + note_ink + TUNER_SCREEN_OCTAVE_GAP - digit->left;
}

uint32_t tuner_screen_pack(const tuner_view_t *view)
{
    if (!view->has_note || view->note[0] < 'A' || view->note[0] > 'G') {
        return TUNER_SCREEN_FRESH; /* Silence: letter 0, everything else neutral. */
    }
    return TUNER_SCREEN_FRESH | (uint32_t)view->note[0] << PACK_LETTER_SHIFT |
           (uint32_t)(view->note[1] == '#') << PACK_SHARP_SHIFT |
           (uint32_t)(clamp(view->cents, -50, 50) + 50) << PACK_CENTS_SHIFT |
           ((uint32_t)view->hint & 3u) << PACK_HINT_SHIFT | (uint32_t)clamp(view->octave, 0, 9) << PACK_OCTAVE_SHIFT;
}

tuner_screen_t tuner_screen_unpack(uint32_t packed)
{
    /* Text labels get a space in silence: GSP can draw an empty string as the missing glyph "?". */
    tuner_screen_t screen = {
        .hint = TUNER_HINT_NONE,
        .note = " ",
        .octave = " ",
        .cents = " ",
        .marker_x = TUNER_SCREEN_MARKER_X_CENTER,
        .color = TUNER_SCREEN_COLOR_IDLE,
        .note_x = TUNER_SCREEN_NOTE_X_IDLE,
        .octave_x = TUNER_SCREEN_OCTAVE_X_IDLE,
    };
    const char letter = (char)(packed >> PACK_LETTER_SHIFT & 0x7Fu);
    if (letter < 'A' || letter > 'G') {
        return screen;
    }
    const int cents = clamp((int)(packed >> PACK_CENTS_SHIFT & 0x7Fu) - 50, -50, 50);
    screen.has_note = true;
    screen.hint = (tuner_hint_t)(packed >> PACK_HINT_SHIFT & 3u);
    screen.color = tuner_screen_color(cents);
    screen.note[0] = letter;
    screen.note[1] = (packed >> PACK_SHARP_SHIFT & 1u) ? '#' : '\0';
    screen.octave[0] = (char)('0' + clamp((int)(packed >> PACK_OCTAVE_SHIFT & 0xFu), 0, 9));
    snprintf(screen.cents, sizeof screen.cents, cents == 0 ? "0 cents" : "%+d cents", cents);
    screen.marker_x = tuner_screen_marker_x(cents);
    place(&screen);
    return screen;
}

uint32_t tuner_screen_color(int cents)
{
    const int distance = cents < 0 ? -cents : cents;
    if (distance <= TUNER_IN_TUNE_CENTS) {
        return TUNER_SCREEN_COLOR_IN_TUNE;
    }
    return distance <= NEAR_CENTS ? TUNER_SCREEN_COLOR_NEAR : TUNER_SCREEN_COLOR_FAR;
}

int tuner_screen_marker_x(int cents)
{
    return TUNER_SCREEN_MARKER_X_MIN + (clamp(cents, -50, 50) + 50) * MARKER_PX_PER_CENT;
}

const char *tuner_screen_hint_text(tuner_hint_t hint)
{
    switch (hint) {
    case TUNER_HINT_UP:
        return "TUNE UP";
    case TUNER_HINT_DOWN:
        return "TUNE DOWN";
    case TUNER_HINT_IN_TUNE:
        return "IN TUNE";
    default:
        return "Play a string";
    }
}
