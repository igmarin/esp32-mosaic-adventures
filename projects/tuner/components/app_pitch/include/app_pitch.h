// SPDX-License-Identifier: Apache-2.0
#ifndef APP_PITCH_H
#define APP_PITCH_H

/**
 * @file
 * Pitch detection for guitar and bass.
 *
 * Plain C using only the standard library, so it builds on a development machine
 * without ESP-IDF. Detection reports 27 Hz to about 1230 Hz, which covers B0 (30.9 Hz)
 * up to D6 (1175 Hz). A pure tone above that range, up to the 3 kHz cutoff of the
 * decimation filter, is rejected, never reported at a lower octave.
 * An analysis of one window is meant to take well under 64 ms on the board.
 * An instance is not thread safe: use each one from a single task.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Sample rate of the analysis, in Hz. */
#define APP_PITCH_RATE_HZ 8000
/** Samples in one analysis window (256 ms at APP_PITCH_RATE_HZ). */
#define APP_PITCH_WINDOW 2048

/** Decimator state and scratch buffers. Opaque; create with app_pitch_create(). */
typedef struct app_pitch app_pitch_t;

/**
 * Allocate a detector. All scratch memory is allocated here, never later.
 *
 * @return New instance owned by the caller, to be released with app_pitch_destroy(),
 *         or NULL when out of memory.
 */
app_pitch_t *app_pitch_create(void);

/**
 * Release a detector.
 *
 * @param pitch Instance from app_pitch_create(), or NULL (then nothing happens).
 *              Must not be used afterwards.
 */
void app_pitch_destroy(app_pitch_t *pitch);

/**
 * Convert 48 kHz interleaved stereo to the left channel at 8 kHz.
 *
 * The anti-alias filter keeps its history between calls, so a continuous
 * stream can be fed in blocks of any size (a multiple of 6 frames).
 *
 * @param pitch  Instance; its filter history is updated. Must not be NULL.
 * @param stereo Interleaved left/right samples, `2 * frames` values. Must not be NULL.
 * @param frames Frames (left/right pairs) in `stereo`. Must be a multiple of 6 (checked with assert).
 * @param out    Receives `frames / 6` samples in the range -1..1. Owned by the caller.
 *               Must not be NULL.
 */
void app_pitch_decimate(app_pitch_t *pitch, const int16_t *stereo, size_t frames, float *out);

/**
 * Find the fundamental frequency of one window.
 *
 * @param pitch  Instance used for scratch memory. Must not be NULL.
 * @param window APP_PITCH_WINDOW samples at APP_PITCH_RATE_HZ, nominally -1..1.
 *               Not modified. Must not be NULL.
 * @param hz     Receives the frequency in Hz, 27 to about 1230, only when the result is true.
 *               Left untouched otherwise. Must not be NULL.
 * @return true when the window holds one clear note that is loud enough; false for
 *         silence, noise, a tone outside the range, a window holding a NaN or infinite
 *         sample, or anything else without a clear pitch. Below 70 Hz (first pass) a reading
 *         also needs RMS 0.012 and clarity 0.90 (from RMS 0.05 up only the usual 0.8 clarity
 *         applies), so quiet room noise near 50 Hz is not a note; quiet bass decay tails there
 *         end a little sooner. A steady hum that passes these thresholds has a clear pitch and
 *         is reported.
 */
bool app_pitch_detect(app_pitch_t *pitch, const float window[APP_PITCH_WINDOW], float *hz);

/**
 * Report the levels measured by the last app_pitch_detect(), also when it returned false.
 *
 * Both values are 0 before the first detection. Use them to tune the thresholds.
 *
 * @param pitch   Instance given to app_pitch_detect(). Must not be NULL.
 * @param rms     Receives the RMS of the last window (full scale is 1); 0 when that window held a
 *                NaN or infinite sample. Owned by the caller. Must not be NULL.
 * @param clarity Receives the clarity of the first-pass peak, 0 to 1, the value compared with
 *                the clarity threshold. It is 0 when no peak in range was found (quiet or
 *                non-finite window, no peak, or a tone above the range); a window rejected for
 *                low clarity still reports its value. Owned by the caller. Must not be NULL.
 */
void app_pitch_levels(const app_pitch_t *pitch, float *rms, float *clarity);

#endif
