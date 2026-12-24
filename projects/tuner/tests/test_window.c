// SPDX-License-Identifier: Apache-2.0
// Unit tests for window_assembler. Run with: make -C projects/tuner/tests

#include "check.h"
#include "window_assembler.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/** Blocks from the start to the first window: 2048 samples at 512 per reading of 8 blocks. */
#define FIRST_WINDOW 32
/** Blocks from a gap to the first window, the block carrying it included: one warm-up reading more. */
#define FIRST_AFTER_GAP 40

/** An assembler, its detector and a second detector that decimates the same audio unbroken. */
typedef struct {
    window_assembler_t assembler;              /**< Instance under test. */
    app_pitch_t *pitch;                        /**< Detector of `assembler`. */
    app_pitch_t *reference;                    /**< Detector that decimates every reading without restarts. */
    float expected[APP_PITCH_WINDOW];          /**< The last samples of the reference. */
    int16_t stereo[WINDOW_READING_FRAMES * 2]; /**< Reading in progress for the reference. */
    size_t blocks;                             /**< Blocks in `stereo`. */
    size_t samples;                            /**< Sample counter of the generated signal. */
    size_t chunk;                              /**< Bytes per commit; 0 means all that fits. */
    uint32_t gap_seen;                         /**< Sum of the gaps the commits reported. */
    uint32_t muted_seen;                       /**< Sum of the muted counts the commits reported. */
} fixture_t;

/** The fixture under test; static because it is too large for a stack. */
static fixture_t f;

/** Start over with fresh instances, feeding `chunk` bytes per commit (0: whole blocks). */
static void start(size_t chunk)
{
    app_pitch_destroy(f.pitch);
    app_pitch_destroy(f.reference);
    memset(&f, 0, sizeof f);
    f.pitch = app_pitch_create();
    f.reference = app_pitch_create();
    CHECK(f.pitch != NULL && f.reference != NULL);
    window_assembler_init(&f.assembler, f.pitch);
    f.chunk = chunk;
}

/** Send one block through the assembler and return the window it made ready, or NULL. */
static const float *send(const window_block_t *block)
{
    const uint8_t *bytes = (const uint8_t *)block;
    const float *window = NULL;
    size_t sent = 0;
    while (sent < sizeof *block) {
        size_t space = 0;
        void *into = window_assembler_input(&f.assembler, &space);
        CHECK(space == sizeof *block - sent);
        const size_t n = f.chunk != 0 && f.chunk < space ? f.chunk : space;
        memcpy(into, bytes + sent, n);
        sent += n;
        const window_step_t step = window_assembler_commit(&f.assembler, n);
        /* Only the commit that completes the block may report anything. */
        CHECK(sent == sizeof *block || (step.gap == 0 && step.muted == 0 && step.window == NULL));
        f.gap_seen += step.gap;
        f.muted_seen += step.muted;
        window = step.window;
    }
    return window;
}

/** A block of a 110 Hz tone that carries on from the previous one. */
static window_block_t tone(uint32_t gap)
{
    window_block_t block = {.gap = gap};
    for (size_t i = 0; i < WINDOW_BLOCK_FRAMES; i++) {
        const float t = (float)f.samples++ / 48000.0f;
        const int16_t v = (int16_t)(8000.0f * sinf(2.0f * 3.14159265f * 110.0f * t));
        block.samples[2 * i] = v;
        block.samples[2 * i + 1] = v;
    }
    return block;
}

/** A block with every sample `level`. */
static window_block_t level_block(uint32_t gap, int16_t level)
{
    window_block_t block = {.gap = gap};
    for (size_t i = 0; i < WINDOW_BLOCK_FRAMES * 2; i++) {
        block.samples[i] = level;
    }
    return block;
}

/** Send `block` and decimate the same audio with the reference. */
static const float *send_both(const window_block_t *block)
{
    memcpy(f.stereo + f.blocks * WINDOW_BLOCK_FRAMES * 2, block->samples, sizeof block->samples);
    if (++f.blocks == WINDOW_READING_BLOCKS) {
        f.blocks = 0;
        memmove(f.expected, f.expected + WINDOW_HOP_SAMPLES, (APP_PITCH_WINDOW - WINDOW_HOP_SAMPLES) * sizeof(float));
        app_pitch_decimate(f.reference, f.stereo, WINDOW_READING_FRAMES,
                           f.expected + APP_PITCH_WINDOW - WINDOW_HOP_SAMPLES);
    }
    return send(block);
}

/**
 * Send `count` tone blocks, the first with `gap`, and check that exactly the `ready`th, then every
 * 8th, gives a window, equal to the reference.
 */
static void expect_windows(size_t count, size_t ready, uint32_t gap)
{
    for (size_t i = 1; i <= count; i++) {
        const window_block_t block = tone(i == 1 ? gap : 0);
        const float *window = send_both(&block);
        const bool due = i >= ready && (i - ready) % WINDOW_READING_BLOCKS == 0;
        CHECK((window != NULL) == due);
        CHECK(window == NULL || memcmp(window, f.expected, sizeof f.expected) == 0);
    }
}

static void test_first_window_and_sliding(void)
{
    start(0);
    expect_windows(FIRST_WINDOW + 4 * WINDOW_READING_BLOCKS, FIRST_WINDOW, 0);
    CHECK(f.gap_seen == 0);
}

static void test_gap_restarts_in_mid_reading(void)
{
    start(0);
    /* Three blocks into a reading, so a partial reading is thrown away with the gap. */
    expect_windows(FIRST_WINDOW + 3, FIRST_WINDOW, 0);
    f.blocks = 0; /* The reference drops the partial reading too. */
    expect_windows(FIRST_AFTER_GAP + 2 * WINDOW_READING_BLOCKS, FIRST_AFTER_GAP, 5);
    CHECK(f.gap_seen == 5);
}

/** The window after a gap holds only audio from after the warm-up reading. */
static void test_warm_up_hides_audio_before_gap(void)
{
    start(0);
    const window_block_t loud = level_block(0, INT16_MAX);
    for (int i = 0; i < FIRST_WINDOW; i++) {
        (void)send(&loud);
    }
    const float *window = NULL;
    for (int i = 0; i < FIRST_AFTER_GAP; i++) {
        const window_block_t quiet = level_block(i == 0 ? 1 : 0, 0);
        window = send(&quiet);
        CHECK((window != NULL) == (i == FIRST_AFTER_GAP - 1));
    }
    /* The filter still held loud audio during the warm-up reading only. */
    for (size_t i = 0; i < APP_PITCH_WINDOW; i++) {
        CHECK(window[i] == 0.0f);
    }
}

static void test_gap_during_restart(void)
{
    start(0);
    /* In the warm-up reading, while refilling, and twice in a row. */
    expect_windows(3, FIRST_WINDOW, 1);
    f.blocks = 0;
    expect_windows(FIRST_AFTER_GAP - 4, FIRST_AFTER_GAP, 1);
    f.blocks = 0;
    expect_windows(1, FIRST_AFTER_GAP, 1);
    f.blocks = 0;
    expect_windows(FIRST_AFTER_GAP, FIRST_AFTER_GAP, 2);
    CHECK(f.gap_seen == 5);
}

/** Bytes split anywhere, the gap header included, give the same windows as whole blocks. */
static void test_partial_blocks(void)
{
    static const size_t chunks[] = {1, 3, 7, 1000, sizeof(window_block_t) - 1};
    for (size_t c = 0; c < sizeof chunks / sizeof chunks[0]; c++) {
        start(chunks[c]);
        expect_windows(FIRST_AFTER_GAP, FIRST_AFTER_GAP, 0x01020304u);
        CHECK(f.gap_seen == 0x01020304u);
    }
}

/** The count of blocks left out on purpose comes out with the gap, however the bytes are split. */
static void test_muted_count(void)
{
    static const size_t chunks[] = {0, 1, 7};
    for (size_t c = 0; c < sizeof chunks / sizeof chunks[0]; c++) {
        start(chunks[c]);
        window_block_t block = level_block(0x00050004u, 0);
        block.muted = 0x00030002u;
        CHECK(send(&block) == NULL);
        CHECK(f.gap_seen == 0x00050004u && f.muted_seen == 0x00030002u);
        block = level_block(0, 0);
        (void)send(&block);
        CHECK(f.muted_seen == 0x00030002u); /* Reported once. */
    }
}

/** An empty receive changes nothing, and a block that never completes gives no window. */
static void test_incomplete_block(void)
{
    start(0);
    expect_windows(FIRST_WINDOW - 1, FIRST_WINDOW, 0);
    size_t space = 0;
    (void)window_assembler_input(&f.assembler, &space);
    CHECK(space == sizeof(window_block_t));
    window_step_t step = window_assembler_commit(&f.assembler, 0);
    CHECK(step.gap == 0 && step.window == NULL);
    step = window_assembler_commit(&f.assembler, sizeof(window_block_t) - 1);
    CHECK(step.gap == 0 && step.window == NULL);
    (void)window_assembler_input(&f.assembler, &space);
    CHECK(space == 1);
}

int main(void)
{
    test_first_window_and_sliding();
    test_gap_restarts_in_mid_reading();
    test_warm_up_hides_audio_before_gap();
    test_gap_during_restart();
    test_partial_blocks();
    test_incomplete_block();
    test_muted_count();
    app_pitch_destroy(f.pitch);
    app_pitch_destroy(f.reference);
    puts("test_window: all passed");
    return 0;
}
