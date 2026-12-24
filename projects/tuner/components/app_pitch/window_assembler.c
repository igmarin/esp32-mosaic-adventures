// SPDX-License-Identifier: Apache-2.0

#include "window_assembler.h"

#include <assert.h>
#include <string.h>

_Static_assert(WINDOW_READING_FRAMES % 6 == 0, "a reading must be a multiple of the decimation factor");
_Static_assert(APP_PITCH_WINDOW % WINDOW_HOP_SAMPLES == 0, "the window must hold a whole number of readings");

/**
 * Throw away the reading in progress and the window: the audio is not continuous from here on.
 *
 * @param assembler Instance to restart.
 */
static void restart(window_assembler_t *assembler)
{
    assembler->blocks = 0;
    assembler->filled = 0;
    assembler->warm_up = true;
}

void window_assembler_init(window_assembler_t *assembler, app_pitch_t *pitch)
{
    memset(assembler, 0, sizeof *assembler);
    assembler->pitch = pitch;
}

void *window_assembler_input(window_assembler_t *assembler, size_t *space)
{
    *space = sizeof assembler->block - assembler->received;
    return (uint8_t *)&assembler->block + assembler->received;
}

window_step_t window_assembler_commit(window_assembler_t *assembler, size_t bytes)
{
    assert(bytes <= sizeof assembler->block - assembler->received);
    window_step_t step = {0};
    assembler->received += bytes;
    if (assembler->received < sizeof assembler->block) {
        return step;
    }
    assembler->received = 0;
    step.gap = assembler->block.gap;
    step.muted = assembler->block.muted;
    if (step.gap != 0) {
        restart(assembler);
    }
    memcpy(assembler->stereo + assembler->blocks * WINDOW_BLOCK_FRAMES * 2, assembler->block.samples,
           sizeof assembler->block.samples);
    if (++assembler->blocks < WINDOW_READING_BLOCKS) {
        return step;
    }
    assembler->blocks = 0;
    float *newest = assembler->window + APP_PITCH_WINDOW - WINDOW_HOP_SAMPLES;
    memmove(assembler->window, assembler->window + WINDOW_HOP_SAMPLES,
            (APP_PITCH_WINDOW - WINDOW_HOP_SAMPLES) * sizeof(float));
    app_pitch_decimate(assembler->pitch, assembler->stereo, WINDOW_READING_FRAMES, newest);
    if (assembler->warm_up) {
        assembler->warm_up = false;
        return step;
    }
    if (assembler->filled < APP_PITCH_WINDOW) {
        assembler->filled += WINDOW_HOP_SAMPLES;
        if (assembler->filled < APP_PITCH_WINDOW) {
            return step;
        }
    }
    step.window = assembler->window;
    return step;
}
