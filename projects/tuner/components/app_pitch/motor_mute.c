// SPDX-License-Identifier: Apache-2.0

#include "motor_mute.h"

int64_t motor_mute_after_on(int64_t now_us)
{
    return now_us + MOTOR_MUTE_PULSE_US + MOTOR_MUTE_TAIL_US;
}

int64_t motor_mute_after_off(int64_t now_us)
{
    return now_us + MOTOR_MUTE_TAIL_US;
}

bool motor_mute_drops(int64_t until_us, int64_t read_end_us)
{
    return read_end_us < until_us;
}
