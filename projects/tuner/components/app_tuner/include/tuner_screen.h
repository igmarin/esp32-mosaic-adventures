// SPDX-License-Identifier: Apache-2.0
#ifndef TUNER_SCREEN_H
#define TUNER_SCREEN_H

/**
 * @file
 * Pure screen logic of the tuner: what each label and the marker show for a tuner_view_t.
 *
 * Plain C with no GSP dependency, so it builds and is tested on a development machine.
 * A view is packed into one 32-bit word so the controller can pass it between tasks through
 * a single atomic, then unpacked on the render task into ready-to-draw text and positions.
 * Every function is pure and may be called from any task.
 */

#include <stdbool.h>
#include <stdint.h>

#include "tuner_model.h"

/** Bit set in every word from tuner_screen_pack(), so a packed view is never 0 ("nothing new"). */
#define TUNER_SCREEN_FRESH (1u << 31)
/** Marker x in px at -50 cents. The marker is 16 px wide, so its center sits on the scale's left end. */
#define TUNER_SCREEN_MARKER_X_MIN 32
/** Marker x in px at +50 cents. */
#define TUNER_SCREEN_MARKER_X_MAX 432
/** Marker x in px at 0 cents, also used in silence. */
#define TUNER_SCREEN_MARKER_X_CENTER 232

/** Ready-to-draw contents of the screen. Text fields are never empty: silence is a space. */
typedef struct {
    bool has_note;     /**< false in silence: the marker is hidden and the hint asks for a string. */
    bool in_tune;      /**< true when the note is drawn green. */
    tuner_hint_t hint; /**< Hint to show; TUNER_HINT_NONE in silence. */
    char note[3];      /**< Note label: "A" or "F#"; " " in silence. */
    char octave[2];    /**< Octave label, one digit "0".."9"; " " in silence. */
    char cents[12];    /**< Cents label: "0 cents", "-12 cents", "+50 cents"; " " in silence. */
    int marker_x;      /**< Marker x in px, TUNER_SCREEN_MARKER_X_MIN..MAX; center in silence. */
} tuner_screen_t;

/**
 * Pack a view into one word for a lock-free mailbox.
 *
 * Cents are clamped to -50..50 and the octave to 0..9. A view without a note, or whose note
 * does not start with a letter A to G, packs as silence. `vibrate` is not packed.
 *
 * @param view View from tuner_model_update(). Must not be NULL.
 * @return Word with TUNER_SCREEN_FRESH set, never 0.
 */
uint32_t tuner_screen_pack(const tuner_view_t *view);

/**
 * Turn a packed view into what the screen draws.
 *
 * @param packed Word from tuner_screen_pack(). TUNER_SCREEN_FRESH alone means silence.
 * @return Screen contents; text fields are NUL terminated and never empty.
 */
tuner_screen_t tuner_screen_unpack(uint32_t packed);

/**
 * Marker position for an offset: 4 px per cent, from TUNER_SCREEN_MARKER_X_MIN at -50 cents
 * to TUNER_SCREEN_MARKER_X_MAX at +50 cents.
 *
 * @param cents Offset in cents; values outside -50..50 are clamped.
 * @return Marker x in px.
 */
int tuner_screen_marker_x(int cents);

/**
 * Text of the hint label.
 *
 * @param hint Hint of the view; unknown values read as TUNER_HINT_NONE.
 * @return Static string: "Play a string", "TUNE UP", "TUNE DOWN" or "IN TUNE".
 */
const char *tuner_screen_hint_text(tuner_hint_t hint);

#endif
