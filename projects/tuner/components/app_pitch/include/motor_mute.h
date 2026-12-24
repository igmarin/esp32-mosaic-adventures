// SPDX-License-Identifier: Apache-2.0
#ifndef MOTOR_MUTE_H
#define MOTOR_MUTE_H

/**
 * @file
 * Buzzes the vibration motor and says which capture blocks to leave out because it was audible.
 *
 * The state is one deadline in microseconds of a monotonic clock: every block whose read ends
 * before it may hold motor noise. While the motor runs the deadline is past any time; once it has
 * stopped, the deadline is the stop plus the tail. A zeroed deadline, before the first buzz, drops
 * nothing.
 *
 * Audio already queued behind the reader was read before the motor started, so it needs no flush.
 *
 * Plain C using only the standard library: the motor, its stop timer and the clock are passed in,
 * so it builds and is tested on a development machine. motor_mute_buzz() is for one task,
 * motor_mute_stop() for the stop timer, motor_mute_drops() for any task.
 */

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

/** How long the motor runs for one buzz, in microseconds. */
#define MOTOR_MUTE_PULSE_US 80000
/** Time the motor still shakes the board after it is switched off. An estimate, not yet measured. */
#define MOTOR_MUTE_SPIN_DOWN_US 120000
/**
 * Age of the oldest sample in a block when its read returns: the BSP's I2S DMA queue (6 buffers of
 * 240 frames at 48 kHz, 30 ms) plus one block (8 ms). Audio this old may still hold motor noise.
 */
#define MOTOR_MUTE_BACKLOG_US 38000
/** How long blocks are still dropped after the motor is switched off. */
#define MOTOR_MUTE_TAIL_US (MOTOR_MUTE_SPIN_DOWN_US + MOTOR_MUTE_BACKLOG_US)

/**
 * One motor. Initialize it with the four functions, all non-NULL, and leave `until_us` zero; it
 * is private to the implementation.
 */
typedef struct {
    int (*motor_set)(bool on);            /**< Switch the motor. Returns 0 on success. */
    int (*stop_after)(uint64_t delay_us); /**< Have motor_mute_stop() called once, later. Returns 0 on success. */
    int64_t (*now_us)(void);              /**< Monotonic clock in microseconds. */
    /** Told of a failure: `on` is true when a buzz did not start, false when the motor did not stop. */
    void (*failed)(bool on, int err);
    _Atomic int64_t until_us; /**< The deadline. */
} motor_mute_t;

/**
 * Vibrate once, without waiting: stop_after() has the motor switched off MOTOR_MUTE_PULSE_US later.
 *
 * Blocks are dropped from before the motor starts, so none that hears it is kept. Does nothing
 * while a buzz is running. If the motor or the timer cannot be started, failed() is called and the
 * motor is switched off with motor_mute_stop().
 *
 * @param mute The motor. Must not be NULL.
 * @return true when a buzz started.
 */
bool motor_mute_buzz(motor_mute_t *mute);

/**
 * Switch the motor off. Call it from the timer armed by stop_after().
 *
 * The tail counts from the real stop, however late that is. A stop that fails is reported and
 * tried again one pulse later; while the retries run every block is dropped and no other buzz
 * starts. If a retry cannot be scheduled, capture resumes after the tail and the next buzz may
 * start, although the motor may still be running.
 *
 * @param mute The motor. Must not be NULL.
 */
void motor_mute_stop(motor_mute_t *mute);

/**
 * Whether a block must be left out. Ask right after each read.
 *
 * @param mute        The motor. Must not be NULL.
 * @param read_end_us The time the read of the block returned, on the same clock as now_us().
 * @return true when the motor is running or the read ended within the tail.
 */
bool motor_mute_drops(const motor_mute_t *mute, int64_t read_end_us);

#endif
