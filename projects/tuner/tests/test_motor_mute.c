// SPDX-License-Identifier: Apache-2.0
// Unit tests for motor_mute against a fake motor, alone and with the assembler, detector and model.
// Run with: make -C projects/tuner/tests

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
/** Time of the first buzz in the single-buzz tests. */
#define START_US 5000000
/** A time no tail reaches: only a running motor still drops it. */
#define MUCH_LATER_US (START_US + 3600000000LL)
/** Error the fakes answer with. */
#define FAKE_ERR 0x103

/** The fake motor, timer and clock. */
static struct {
    int64_t now;        /**< The clock. */
    int64_t switch_us;  /**< Time that switching the motor off takes. */
    bool on;            /**< Whether the motor runs. */
    bool fires_at_once; /**< The next stop timer fires before stop_after() returns. */
    int on_err;         /**< Answer of motor_set(true). */
    int off_err;        /**< Answer of motor_set(false). */
    int timer_err;      /**< Answer of stop_after(). */
    int ons;            /**< Calls of motor_set(true). */
    int offs;           /**< Calls of motor_set(false). */
    int timers;         /**< Calls of stop_after(). */
    uint64_t delay_us;  /**< Delay of the last stop_after(). */
    int start_failures; /**< Calls of failed(true, ...). */
    int stop_failures;  /**< Calls of failed(false, ...). */
    int reported;       /**< Error of the last failed(). */
} fake;

static motor_mute_t motor;

static int fake_motor_set(bool on)
{
    if (on) {
        fake.ons++;
        CHECK(motor_mute_drops(&motor, fake.now)); /* Muted before the motor can be heard. */
        if (fake.on_err == 0) {
            fake.on = true;
        }
        return fake.on_err;
    }
    fake.offs++;
    fake.now += fake.switch_us;
    if (fake.off_err == 0) {
        fake.on = false;
    }
    return fake.off_err;
}

static int fake_stop_after(uint64_t delay_us)
{
    fake.timers++;
    fake.delay_us = delay_us;
    if (fake.timer_err == 0 && fake.fires_at_once) {
        fake.fires_at_once = false;
        fake.off_err = 0;
        fake.now += (int64_t)delay_us;
        motor_mute_stop(&motor);
    }
    return fake.timer_err;
}

static int64_t fake_now(void)
{
    return fake.now;
}

static void fake_failed(bool on, int err)
{
    if (on) {
        fake.start_failures++;
    } else {
        fake.stop_failures++;
    }
    fake.reported = err;
}

/** A motor that has not buzzed yet, at time `now`. */
static void start(int64_t now)
{
    memset(&fake, 0, sizeof fake);
    fake.now = now;
    motor = (motor_mute_t){
        .motor_set = fake_motor_set,
        .stop_after = fake_stop_after,
        .now_us = fake_now,
        .failed = fake_failed,
    };
}

/** Whether exactly the blocks read before `until` are dropped. */
static bool muted_until(int64_t until)
{
    return motor_mute_drops(&motor, until - 1) && !motor_mute_drops(&motor, until);
}

/** With no buzz yet, the zero deadline drops nothing. */
static void test_no_buzz_drops_nothing(void)
{
    start(0);
    CHECK(!motor_mute_drops(&motor, 0));
    CHECK(!motor_mute_drops(&motor, 1));
}

/** The tail covers the motor spinning down and the audio still queued. */
static void test_tail(void)
{
    CHECK(MOTOR_MUTE_TAIL_US == MOTOR_MUTE_SPIN_DOWN_US + MOTOR_MUTE_BACKLOG_US);
    CHECK(MOTOR_MUTE_BACKLOG_US >= QUEUE_US + BLOCK_US);
}

/** While the motor runs every block is dropped and no other buzz starts; then only the tail is. */
static void test_read_during_pulse(void)
{
    start(START_US);
    CHECK(motor_mute_buzz(&motor));
    CHECK(fake.on && fake.ons == 1 && fake.timers == 1 && fake.delay_us == MOTOR_MUTE_PULSE_US);
    CHECK(motor_mute_drops(&motor, START_US));
    CHECK(motor_mute_drops(&motor, MUCH_LATER_US));
    CHECK(!motor_mute_buzz(&motor));
    CHECK(fake.ons == 1 && fake.timers == 1);

    fake.now += MOTOR_MUTE_PULSE_US;
    motor_mute_stop(&motor);
    CHECK(!fake.on && fake.timers == 1);
    CHECK(muted_until(START_US + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US));
    CHECK(fake.start_failures == 0 && fake.stop_failures == 0);

    CHECK(motor_mute_buzz(&motor)); /* The tail does not hold back the next buzz. */
    CHECK(fake.ons == 2);
}

/** A stop timer that fires late still gets the whole tail, counted from when the motor is off. */
static void test_late_stop(void)
{
    start(START_US);
    CHECK(motor_mute_buzz(&motor));
    fake.now = START_US + 1000000;
    fake.switch_us = 500;
    CHECK(motor_mute_drops(&motor, fake.now));
    motor_mute_stop(&motor);
    CHECK(muted_until(START_US + 1000000 + 500 + MOTOR_MUTE_TAIL_US));
}

/** A motor or a timer that does not start: the motor is switched off and the tail is dropped. */
static void test_failed_start(void)
{
    for (int timer_fails = 0; timer_fails < 2; timer_fails++) {
        start(START_US);
        fake.on_err = timer_fails ? 0 : FAKE_ERR;
        fake.timer_err = timer_fails ? FAKE_ERR : 0;
        CHECK(!motor_mute_buzz(&motor));
        CHECK(fake.start_failures == 1 && fake.stop_failures == 0 && fake.reported == FAKE_ERR);
        CHECK(!fake.on && fake.offs == 1 && fake.timers == timer_fails);
        CHECK(muted_until(START_US + MOTOR_MUTE_TAIL_US));

        fake.on_err = 0;
        fake.timer_err = 0;
        CHECK(motor_mute_buzz(&motor));
    }
}

/**
 * A failed start whose stop fails too: both are reported, the start first, and the stop is retried.
 * `reported` holds the last error, so the two get different codes.
 */
static void test_failed_start_and_stop(void)
{
    /* The motor does not start: capture stays muted until a retry of the stop works. */
    start(START_US);
    fake.on_err = FAKE_ERR;
    fake.off_err = FAKE_ERR + 1;
    CHECK(!motor_mute_buzz(&motor));
    CHECK(fake.start_failures == 1 && fake.stop_failures == 1 && fake.reported == FAKE_ERR + 1);
    CHECK(fake.offs == 1 && fake.timers == 1 && fake.delay_us == MOTOR_MUTE_PULSE_US);
    CHECK(motor_mute_drops(&motor, MUCH_LATER_US));
    CHECK(!motor_mute_buzz(&motor));
    CHECK(fake.ons == 1);

    fake.off_err = 0;
    fake.now += MOTOR_MUTE_PULSE_US;
    motor_mute_stop(&motor);
    CHECK(muted_until(START_US + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US));

    /* No timer for the stop or its retry: capture resumes after the tail although the motor runs on. */
    start(START_US);
    fake.timer_err = FAKE_ERR;
    fake.off_err = FAKE_ERR + 1;
    CHECK(!motor_mute_buzz(&motor));
    CHECK(fake.start_failures == 1 && fake.stop_failures == 1 && fake.reported == FAKE_ERR + 1);
    CHECK(fake.on && fake.offs == 1 && fake.timers == 2);
    CHECK(muted_until(START_US + MOTOR_MUTE_TAIL_US));
}

/** A stop that fails is retried one pulse later, muted and with no other buzz until it works. */
static void test_failed_stop_is_retried(void)
{
    start(START_US);
    CHECK(motor_mute_buzz(&motor));
    fake.now += MOTOR_MUTE_PULSE_US;
    fake.off_err = FAKE_ERR;
    motor_mute_stop(&motor);
    CHECK(fake.stop_failures == 1 && fake.start_failures == 0 && fake.reported == FAKE_ERR);
    CHECK(fake.on && fake.timers == 2 && fake.delay_us == MOTOR_MUTE_PULSE_US);
    CHECK(motor_mute_drops(&motor, MUCH_LATER_US));
    CHECK(!motor_mute_buzz(&motor));

    fake.off_err = 0;
    fake.now += MOTOR_MUTE_PULSE_US;
    motor_mute_stop(&motor);
    CHECK(!fake.on && fake.timers == 2);
    CHECK(muted_until(START_US + 2 * MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US));
}

/** With no retry possible, capture resumes after the tail and the next buzz may start. */
static void test_failed_retry_scheduling(void)
{
    start(START_US);
    CHECK(motor_mute_buzz(&motor));
    fake.now += MOTOR_MUTE_PULSE_US;
    fake.off_err = FAKE_ERR;
    fake.timer_err = FAKE_ERR + 1;
    motor_mute_stop(&motor);
    CHECK(fake.stop_failures == 1 && fake.reported == FAKE_ERR && fake.timers == 2);
    CHECK(muted_until(START_US + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US));

    fake.off_err = 0;
    fake.timer_err = 0;
    CHECK(motor_mute_buzz(&motor));
}

/** The stop timer may have run before stop_after() returns: what it wrote is not overwritten. */
static void test_timer_may_fire_at_once(void)
{
    start(START_US);
    fake.fires_at_once = true;
    CHECK(motor_mute_buzz(&motor));
    CHECK(muted_until(START_US + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US));

    start(START_US);
    CHECK(motor_mute_buzz(&motor));
    fake.off_err = FAKE_ERR;
    fake.fires_at_once = true; /* The retry, which succeeds. */
    motor_mute_stop(&motor);
    CHECK(!fake.on);
    CHECK(muted_until(START_US + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US));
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
    start(0);

    int64_t motor_start = -1;
    uint32_t gap = 0, muted = 0, muted_reported = 0;
    int buzzes = 0, readings_after = 0;
    for (int64_t now = BLOCK_US; now <= 3000000; now += BLOCK_US) {
        if (fake.on && now >= motor_start + MOTOR_MUTE_PULSE_US) {
            fake.now = motor_start + MOTOR_MUTE_PULSE_US;
            motor_mute_stop(&motor);
        }
        const int64_t captured = now - QUEUE_US - BLOCK_US;
        const bool motor_audible = motor_start >= 0 && captured + BLOCK_US > motor_start &&
                                   captured < motor_start + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_SPIN_DOWN_US;
        window_block_t block = tone_at(captured, motor_audible ? 175.0f : 110.0f);
        if (motor_mute_drops(&motor, now)) {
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
            fake.now = now;
            CHECK(motor_mute_buzz(&motor));
        }
    }
    CHECK(buzzes == 1);
    CHECK(readings_after > 10);
    CHECK(muted_reported == (MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US - 1) / BLOCK_US);
    app_pitch_destroy(pitch);
}

int main(void)
{
    test_no_buzz_drops_nothing();
    test_tail();
    test_read_during_pulse();
    test_late_stop();
    test_failed_start();
    test_failed_start_and_stop();
    test_failed_stop_is_retried();
    test_failed_retry_scheduling();
    test_timer_may_fire_at_once();
    test_one_buzz_and_no_motor_audio();
    puts("test_motor_mute: all passed");
    return 0;
}
