// SPDX-License-Identifier: Apache-2.0
#ifndef WINDOW_ASSEMBLER_H
#define WINDOW_ASSEMBLER_H

/**
 * @file
 * Builds the sliding analysis window of app_pitch from capture blocks.
 *
 * A producer fills window_block_t blocks of 48 kHz stereo audio. The consumer receives their bytes,
 * in any chunk sizes, straight into the assembler: ask window_assembler_input() where they go, write
 * them there and report the count with window_assembler_commit(). Every WINDOW_READING_BLOCKS blocks
 * form one reading, which is decimated to 8 kHz and slides the window by WINDOW_HOP_SAMPLES.
 *
 * A block with a non-zero gap restarts the window: the reading in progress is thrown away, the next
 * complete reading only refreshes the decimator filter, and no window is ready until it again holds
 * APP_PITCH_WINDOW real samples. So no window mixes audio from before and after a gap. At the start
 * there is no such warm-up reading: the filter history is silence.
 *
 * Plain C using only the standard library. An instance is not thread safe: use each one from a
 * single task.
 */

#include "app_pitch.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Stereo frames per capture block: 8 ms at 48 kHz, short enough to keep up with the I2S queue (20-30 ms). */
#define WINDOW_BLOCK_FRAMES 384
/** Blocks in one reading. 8 * 384 = 3072 frames (64 ms), a multiple of 6 as the decimator needs. */
#define WINDOW_READING_BLOCKS 8
/** Stereo frames in one reading. */
#define WINDOW_READING_FRAMES (WINDOW_BLOCK_FRAMES * WINDOW_READING_BLOCKS)
/** Samples at 8 kHz that one reading adds to the window. */
#define WINDOW_HOP_SAMPLES (WINDOW_READING_FRAMES / 6)

/**
 * One capture block, as it travels from the producer to the assembler.
 *
 * The counts are in-band: they ride in the same bytes as the audio, so a byte stream keeps them in
 * order with the audio and no second channel can race with them.
 */
typedef struct {
    uint32_t gap;                             /**< Blocks lost or left out on purpose just before this one. */
    uint32_t muted;                           /**< How many of `gap` were left out on purpose; not above `gap`. */
    int16_t samples[WINDOW_BLOCK_FRAMES * 2]; /**< Interleaved left/right samples at 48 kHz. */
} window_block_t;

/**
 * State and buffers of the assembler, about 22 KB: too large for a task stack. Fill it only with
 * window_assembler_init(); the fields are private to the implementation and are exposed so the
 * caller chooses the memory it lives in.
 */
typedef struct {
    window_block_t block;                      /**< Block being received. */
    int16_t stereo[WINDOW_READING_FRAMES * 2]; /**< Blocks of the reading in progress. */
    float window[APP_PITCH_WINDOW];            /**< Analysis window at 8 kHz, newest samples last. */
    app_pitch_t *pitch;                        /**< Decimator; not owned. */
    size_t received;                           /**< Bytes of `block` received so far. */
    size_t blocks;                             /**< Blocks collected for the reading in progress. */
    size_t filled;                             /**< Real samples in `window`, up to APP_PITCH_WINDOW. */
    bool warm_up;                              /**< The next reading only refreshes the filter. */
} window_assembler_t;

/** What one window_assembler_commit() produced. */
typedef struct {
    uint32_t gap;        /**< `gap` of the block this commit completed; 0 if none did or nothing was lost. */
    uint32_t muted;      /**< `muted` of that block; 0 if none did. */
    const float *window; /**< APP_PITCH_WINDOW samples ready to analyze, or NULL. Valid until the next commit. */
} window_step_t;

/**
 * Reset an assembler to its start state: no audio received and an empty window.
 *
 * @param assembler Instance to initialize. Must not be NULL.
 * @param pitch     Detector used to decimate; its filter history belongs to this stream from here on.
 *                  Must be freshly created (silent history), not NULL, and must outlive the assembler.
 */
void window_assembler_init(window_assembler_t *assembler, app_pitch_t *pitch);

/**
 * Tell where the next bytes of the block stream go.
 *
 * @param assembler Instance from window_assembler_init(). Must not be NULL.
 * @param space     Receives the bytes still missing from the current block, 1 to
 *                  sizeof(window_block_t). Must not be NULL.
 * @return Where to write up to `*space` bytes, inside the assembler.
 */
void *window_assembler_input(window_assembler_t *assembler, size_t *space);

/**
 * Account for bytes written at window_assembler_input().
 *
 * A block that is still incomplete only waits for more bytes. A complete block restarts the window
 * if its gap is non-zero (see the file comment) and joins the reading in progress.
 *
 * @param assembler Instance from window_assembler_init(); updated. Must not be NULL.
 * @param bytes     Bytes written, 0 to the space reported by window_assembler_input() (checked with
 *                  assert). 0 changes nothing.
 * @return The gap of a completed block and, when it completed a reading that left the window full,
 *         the window.
 */
window_step_t window_assembler_commit(window_assembler_t *assembler, size_t bytes);

#endif
