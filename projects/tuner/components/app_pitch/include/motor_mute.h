// SPDX-License-Identifier: Apache-2.0
#ifndef MOTOR_MUTE_H
#define MOTOR_MUTE_H

/**
 * @file
 * Which capture blocks to leave out because the vibration motor was audible in them.
 *
 * The producer of capture blocks asks, right after each read, whether the block may hold motor
 * noise. The answer comes from a deadline in microseconds of a monotonic clock: the caller keeps
 * it, sets it with motor_mute_after_on() before it starts the motor and with
 * motor_mute_after_off() once it has stopped it, and drops every block whose read ends before it.
 * A deadline of 0 drops nothing.
 *
 * Audio already queued behind the reader was read before the motor started, so it needs no flush.
 *
 * Plain C using only the standard library. The functions keep no state, so they are safe from any
 * task; sharing the deadline between tasks is up to the caller.
 */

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
 * Deadline for a buzz that is about to start.
 *
 * @param now_us The time just before the motor is switched on.
 * @return The end of the pulse plus the tail.
 */
int64_t motor_mute_after_on(int64_t now_us);

/**
 * Deadline once the motor has been switched off, so a late stop still gets the whole tail.
 *
 * @param now_us The time just after the motor was switched off.
 * @return `now_us` plus the tail.
 */
int64_t motor_mute_after_off(int64_t now_us);

/**
 * Whether a block must be left out.
 *
 * @param until_us    Deadline from motor_mute_after_on() or motor_mute_after_off(), or 0.
 * @param read_end_us The time the read of the block returned.
 * @return true when the read ended before the deadline.
 */
bool motor_mute_drops(int64_t until_us, int64_t read_end_us);

#endif
