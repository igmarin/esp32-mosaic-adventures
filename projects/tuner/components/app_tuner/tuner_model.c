// SPDX-License-Identifier: Apache-2.0

#include "tuner_model.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/** Readings in the median. */
#define MEDIAN_SIZE 3
/** Consecutive missed updates after which the note is cleared. */
#define MISSES_TO_CLEAR 4
/** Offset in cents within which a note counts as in tune. */
#define IN_TUNE_CENTS 3
/** Offset in cents beyond which vibration is armed again. */
#define REARM_CENTS 6

/** MIDI numbers of the open strings, lowest first. */
static const int GUITAR_MIDI[] = {40, 45, 50, 55, 59, 64};
static const int BASS_MIDI[] = {28, 33, 38, 43};

static const char *const NOTE_NAMES[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

void tuner_model_init(tuner_model_t *model)
{
    memset(model, 0, sizeof *model);
    model->last_midi = -1;
    model->armed = true;
}

/** Median of the readings kept; the newest one while fewer than three exist. */
static float shown_hz(const tuner_model_t *model)
{
    const float *r = model->recent;
    if (model->count < MEDIAN_SIZE) {
        return r[model->count - 1];
    }
    float a = r[0], b = r[1], c = r[2];
    return fmaxf(fminf(a, b), fminf(fmaxf(a, b), c));
}

/** Add a reading, dropping the oldest when three are kept. */
static void push(tuner_model_t *model, float hz)
{
    if (model->count == MEDIAN_SIZE) {
        model->recent[0] = model->recent[1];
        model->recent[1] = model->recent[2];
        model->count--;
    }
    model->recent[model->count++] = hz;
}

/** Index of the string closest to a fractional MIDI position, by distance in cents; the lower one on a tie. */
static int nearest_string(tuner_instrument_t instrument, double midi)
{
    const int *strings = instrument == TUNER_BASS ? BASS_MIDI : GUITAR_MIDI;
    int n = instrument == TUNER_BASS ? (int)(sizeof BASS_MIDI / sizeof BASS_MIDI[0])
                                     : (int)(sizeof GUITAR_MIDI / sizeof GUITAR_MIDI[0]);
    int best = 0;
    for (int i = 1; i < n; i++) {
        if (fabs(midi - strings[i]) < fabs(midi - strings[best])) {
            best = i;
        }
    }
    return best;
}

/** View of the stored readings. Sets `*midi` and `*cents` for the caller's arming logic. */
static tuner_view_t make_view(const tuner_model_t *model, tuner_instrument_t instrument, int *midi, int *cents)
{
    double position = 69.0 + 12.0 * log2((double)shown_hz(model) / 440.0);
    *midi = (int)lround(position);
    *cents = (int)lround((position - *midi) * 100.0);

    tuner_view_t view = {.has_note = true, .string_index = nearest_string(instrument, position)};
    strcpy(view.note, NOTE_NAMES[((*midi % 12) + 12) % 12]);
    view.cents = *cents;
    if (abs(*cents) <= IN_TUNE_CENTS) {
        view.hint = TUNER_HINT_IN_TUNE;
    } else {
        view.hint = *cents < 0 ? TUNER_HINT_UP : TUNER_HINT_DOWN;
    }
    return view;
}

tuner_view_t tuner_model_update(tuner_model_t *model, tuner_instrument_t instrument, bool detected, float hz)
{
    int midi = 0;
    int cents = 0;

    /* isfinite() also rejects NaN; an infinite frequency would make lround() undefined in make_view(). */
    if (!detected || !isfinite(hz) || hz <= 0.0f) {
        if (model->misses < MISSES_TO_CLEAR) {
            model->misses++;
        }
        if (model->misses >= MISSES_TO_CLEAR) {
            model->count = 0;
        }
        if (model->count == 0) {
            return (tuner_view_t){.hint = TUNER_HINT_NONE, .string_index = -1};
        }
        return make_view(model, instrument, &midi, &cents);
    }

    model->misses = 0;
    push(model, hz);
    tuner_view_t view = make_view(model, instrument, &midi, &cents);

    /* Arming and vibration use only a full median. The newest reading alone is unsettled, so a
     * stray one after silence must neither re-arm nor change the note we compare against. */
    if (model->count == MEDIAN_SIZE) {
        if (midi != model->last_midi || abs(cents) > REARM_CENTS) {
            model->armed = true;
        }
        model->last_midi = midi;
        if (model->armed && view.hint == TUNER_HINT_IN_TUNE) {
            model->armed = false;
            view.vibrate = true;
        }
    }
    return view;
}
