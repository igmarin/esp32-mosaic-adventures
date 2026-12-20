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

/** `value` limited to lo..hi. */
static int clamp(int value, int lo, int hi)
{
    return value < lo ? lo : value > hi ? hi : value;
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
    };
    const char letter = (char)(packed >> PACK_LETTER_SHIFT & 0x7Fu);
    if (letter < 'A' || letter > 'G') {
        return screen;
    }
    const int cents = clamp((int)(packed >> PACK_CENTS_SHIFT & 0x7Fu) - 50, -50, 50);
    screen.has_note = true;
    screen.hint = (tuner_hint_t)(packed >> PACK_HINT_SHIFT & 3u);
    screen.in_tune = screen.hint == TUNER_HINT_IN_TUNE;
    screen.note[0] = letter;
    screen.note[1] = (packed >> PACK_SHARP_SHIFT & 1u) ? '#' : '\0';
    screen.octave[0] = (char)('0' + clamp((int)(packed >> PACK_OCTAVE_SHIFT & 0xFu), 0, 9));
    snprintf(screen.cents, sizeof screen.cents, cents == 0 ? "0 cents" : "%+d cents", cents);
    screen.marker_x = tuner_screen_marker_x(cents);
    return screen;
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
