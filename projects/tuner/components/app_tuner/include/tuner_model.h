// SPDX-License-Identifier: Apache-2.0
#ifndef TUNER_MODEL_H
#define TUNER_MODEL_H

/**
 * @file
 * Turns a stream of pitch readings into what the tuner screen shows.
 *
 * Plain C using only the standard library, so it builds on a development machine
 * without ESP-IDF. Chromatic: any note is shown, with no instrument or string. A4 = 440 Hz,
 * and octaves follow scientific pitch notation (each starts at C, A4 is in octave 4).
 * Call tuner_model_update() once per analysis window.
 * An instance is not thread safe: use each one from a single task.
 */

#include <stdbool.h>

/** Largest offset in cents, either way, that counts as in tune; the hint and the screen color share it. */
#define TUNER_IN_TUNE_CENTS 3

/** What to tell the player about the shown note. */
typedef enum {
    TUNER_HINT_NONE,    /**< No note is shown. */
    TUNER_HINT_UP,      /**< Flat by more than 3 cents: tighten the string. */
    TUNER_HINT_DOWN,    /**< Sharp by more than 3 cents: loosen the string. */
    TUNER_HINT_IN_TUNE, /**< Within 3 cents of the note, either way. */
} tuner_hint_t;

/** Everything the screen shows after one update. Plain value, no ownership. */
typedef struct {
    bool has_note;     /**< false when nothing is playing; every other field is then neutral. */
    char note[3];      /**< Note name without octave, "A" or "F#", NUL terminated; "" without a note. */
    int cents;         /**< Offset from the note, rounded to whole cents, -50..50; 0 without a note. */
    tuner_hint_t hint; /**< Which way to turn the peg; TUNER_HINT_NONE without a note. */
    int octave;        /**< Octave in scientific pitch notation, 2 for E2, 4 for A4; -1 without a note. */
    bool vibrate;      /**< true in exactly one update per in-tune arrival; the caller buzzes once. */
} tuner_view_t;

/**
 * State of the tuner. Fill it only with tuner_model_init(); the fields are private
 * to the implementation and are exposed so the caller can place it on a stack or in a struct.
 */
typedef struct {
    float recent[3]; /**< Last readings in Hz, oldest first; only the first `count` are valid. */
    int count;       /**< Readings stored, 0..3. */
    int misses;      /**< Consecutive updates without a detection, saturating at 4. */
    int last_midi;   /**< MIDI number of the note of the last full median of three readings, -1 before the first one. */
    bool armed;      /**< true when the next in-tune reading may vibrate. */
} tuner_model_t;

/**
 * Reset a model to its start state: no note, ready to vibrate.
 *
 * @param model Instance to initialize. Must not be NULL.
 */
void tuner_model_init(tuner_model_t *model);

/**
 * Feed one analysis result and get the view to show.
 *
 * The note shown is the median of the last three readings, so one wrong reading does
 * not flicker; until three readings exist, the newest one is shown. Up to three missed
 * updates in a row keep the last note on screen; the fourth clears it. Vibration fires once
 * when the shown note first gets within 3 cents, and again only after the note changes or the
 * offset passes 6 cents; silence alone does not re-arm it. Only a full median of three
 * readings can vibrate or re-arm, so after silence the first two readings never do.
 *
 * @param model    Instance from tuner_model_init(); updated.
 * @param detected Whether app_pitch_detect() found a note in this window.
 * @param hz       Detected frequency in Hz, 27 to about 1230 as app_pitch_detect() reports it.
 *                 Ignored when `detected` is false. A zero, negative, NaN or infinite value
 *                 counts as a missed update even when `detected` is true.
 * @return The view to draw. The octave is that of the rounded note, so a reading slightly
 *         flat of C4 shows C in octave 4.
 */
tuner_view_t tuner_model_update(tuner_model_t *model, bool detected, float hz);

#endif
