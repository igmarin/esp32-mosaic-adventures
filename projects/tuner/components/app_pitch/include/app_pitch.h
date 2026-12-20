// SPDX-License-Identifier: Apache-2.0
#ifndef APP_PITCH_H
#define APP_PITCH_H

/**
 * @file
 * Pitch detection for guitar and bass.
 *
 * Plain C using only the standard library, so it builds on a development machine
 * without ESP-IDF. Detection covers B0 (30.9 Hz) to about 1 kHz at A4 = 440 Hz.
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
 * @param pitch  Instance; its filter history is updated.
 * @param stereo Interleaved left/right samples, `2 * frames` values.
 * @param frames Frames (left/right pairs) in `stereo`. Must be a multiple of 6.
 * @param out    Receives `frames / 6` samples in the range -1..1. Owned by the caller.
 */
void app_pitch_decimate(app_pitch_t *pitch, const int16_t *stereo, size_t frames, float *out);

/**
 * Find the fundamental frequency of one window.
 *
 * @param pitch  Instance used for scratch memory.
 * @param window APP_PITCH_WINDOW samples at APP_PITCH_RATE_HZ, nominally -1..1.
 *               Not modified.
 * @param hz     Receives the frequency in Hz, about 27 to 1150, only when the result is true.
 *               Left untouched otherwise.
 * @return true when the window holds one clear note that is loud enough; false for
 *         silence, noise or anything else without a clear pitch. A steady hum above the
 *         level threshold has a clear pitch and is reported as a note.
 */
bool app_pitch_detect(app_pitch_t *pitch, const float window[APP_PITCH_WINDOW], float *hz);

/**
 * Report the levels measured by the last app_pitch_detect(), also when it returned false.
 *
 * Both values are 0 before the first detection. Use them to tune the thresholds.
 *
 * @param pitch   Instance given to app_pitch_detect().
 * @param rms     Receives the RMS of the last window (full scale is 1). Owned by the caller.
 * @param clarity Receives the clarity of the first-pass peak, 0 to 1, the value compared with
 *                the clarity threshold. It is 0 when no peak was computed (quiet window or no peak).
 *                Owned by the caller.
 */
void app_pitch_levels(const app_pitch_t *pitch, float *rms, float *clarity);

#endif
