// SPDX-License-Identifier: Apache-2.0
// Unit tests for motor_mute, alone and with the assembler, detector and model. Run with: make -C projects/tuner/tests

#include "check.h"
#include "motor_mute.h"
#include "tuner_model.h"
#include "window_assembler.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/** Duration of one capture block in microseconds. */
#define BLOCK_US 8000
/** Age of the newest sample of a block when its read returns: the I2S DMA queue. */
#define QUEUE_US 30000

/** Audio is dropped from the motor start until the tail after the pulse has passed. */
static void test_deadline_after_motor_on(void)
{
    const int64_t now = 5000000;
    const int64_t until = motor_mute_after_on(now);
    CHECK(until == now + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US);
    CHECK(motor_mute_drops(until, now));
    CHECK(motor_mute_drops(until, until - 1));
    CHECK(!motor_mute_drops(until, until));
}

/** A stop timer that fires late still gets the whole tail. */
static void test_deadline_after_motor_off(void)
{
    const int64_t late = 9000000;
    CHECK(motor_mute_after_off(late) == late + MOTOR_MUTE_TAIL_US);
    CHECK(MOTOR_MUTE_TAIL_US == MOTOR_MUTE_SPIN_DOWN_US + MOTOR_MUTE_BACKLOG_US);
    CHECK(MOTOR_MUTE_BACKLOG_US >= QUEUE_US + BLOCK_US);
}

/** With no buzz yet, the zero deadline drops nothing. */
static void test_no_buzz_drops_nothing(void)
{
    CHECK(!motor_mute_drops(0, 0));
    CHECK(!motor_mute_drops(0, 1));
}

/** The assembler under test; static because it is too large for a stack. */
static window_assembler_t assembler;

/** A block of a tone of `hz` captured from `start_us` on. */
static window_block_t tone_at(int64_t start_us, float hz)
{
    window_block_t block = {0};
    for (size_t i = 0; i < WINDOW_BLOCK_FRAMES; i++) {
        const double t = (double)start_us / 1e6 + (double)i / 48000.0;
        const int16_t v = (int16_t)(8000.0 * sin(2.0 * 3.14159265358979 * (double)hz * t));
        block.samples[2 * i] = v;
        block.samples[2 * i + 1] = v;
    }
    return block;
}

/**
 * An in-tune A2 played through the whole pipeline, with a motor that is loud from its start until it
 * has spun down: one buzz, no reading that hears the motor, and the note stays A2 afterwards.
 */
static void test_one_buzz_and_no_motor_audio(void)
{
    app_pitch_t *pitch = app_pitch_create();
    CHECK(pitch != NULL);
    window_assembler_init(&assembler, pitch);
    tuner_model_t model;
    tuner_model_init(&model);

    int64_t until = 0;
    int64_t motor_start = -1;
    uint32_t gap = 0, muted = 0, muted_reported = 0;
    int buzzes = 0, readings_after = 0;
    for (int64_t now = BLOCK_US; now <= 3000000; now += BLOCK_US) {
        const int64_t captured = now - QUEUE_US - BLOCK_US;
        const bool motor_audible = motor_start >= 0 && captured + BLOCK_US > motor_start &&
                                   captured < motor_start + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_SPIN_DOWN_US;
        window_block_t block = tone_at(captured, motor_audible ? 175.0f : 110.0f);
        if (motor_mute_drops(until, now)) {
            gap++;
            muted++;
            continue;
        }
        CHECK(!motor_audible);
        block.gap = gap;
        block.muted = muted;
        gap = 0;
        muted = 0;
        size_t space = 0;
        memcpy(window_assembler_input(&assembler, &space), &block, sizeof block);
        const window_step_t step = window_assembler_commit(&assembler, sizeof block);
        muted_reported += step.muted;
        CHECK(step.gap == step.muted);
        if (step.window == NULL) {
            continue;
        }
        float hz = 0.0f;
        const bool found = app_pitch_detect(pitch, step.window, &hz);
        const tuner_view_t view = tuner_model_update(&model, found, hz);
        if (buzzes > 0) {
            readings_after++;
            CHECK(found && view.has_note && strcmp(view.note, "A") == 0 && view.octave == 2);
            CHECK(view.hint == TUNER_HINT_IN_TUNE);
        }
        if (view.vibrate) {
            buzzes++;
            motor_start = now;
            until = motor_mute_after_on(now);
        }
    }
    CHECK(buzzes == 1);
    CHECK(readings_after > 10);
    CHECK(muted_reported == (MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US - 1) / BLOCK_US);
    app_pitch_destroy(pitch);
}

int main(void)
{
    test_deadline_after_motor_on();
    test_deadline_after_motor_off();
    test_no_buzz_drops_nothing();
    test_one_buzz_and_no_motor_audio();
    puts("test_motor_mute: all passed");
    return 0;
}
