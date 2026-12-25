// SPDX-License-Identifier: Apache-2.0

#include "motor_mute.h"

/** Deadline while the motor runs: no read ends after it, and no real deadline reaches it. */
#define RUNNING INT64_MAX

bool motor_mute_buzz(motor_mute_t *mute)
{
    if (atomic_load(&mute->until_us) == RUNNING) {
        return false;
    }
    atomic_store(&mute->until_us, RUNNING);
    int err = mute->motor_set(true);
    if (err == 0) {
        /* Nothing writes the deadline after this: the timer may already have stopped the motor. */
        err = mute->stop_after(MOTOR_MUTE_PULSE_US);
    }
    if (err != 0) {
        mute->failed(true, err);
        /* Never leave it on without a timer to stop it. It may have run, so this mutes the tail. */
        motor_mute_stop(mute);
        return false;
    }
    return true;
}

void motor_mute_stop(motor_mute_t *mute)
{
    const int err = mute->motor_set(false);
    const int64_t stopped = mute->now_us();
    if (err != 0) {
        mute->failed(false, err);
        if (mute->stop_after(MOTOR_MUTE_PULSE_US) == 0) {
            return; /* Still RUNNING, so capture stays muted until the next attempt. */
        }
    }
    atomic_store(&mute->until_us, stopped + MOTOR_MUTE_TAIL_US);
}

bool motor_mute_drops(const motor_mute_t *mute, int64_t read_end_us)
{
    return read_end_us < atomic_load(&mute->until_us);
}
