// SPDX-License-Identifier: Apache-2.0

#include "presence_sensor.h"

bool presence_sensor_times_ok(uint32_t poll_ms, uint32_t away_ms)
{
    return poll_ms <= PRESENCE_SENSOR_GAP_MS / 2 && away_ms >= 2 * PRESENCE_SENSOR_GAP_MS;
}

void presence_sensor_init(presence_sensor_t *sensor, uint32_t away_ms, uint32_t warmup_ms)
{
    *sensor = (presence_sensor_t){.away_ms = away_ms, .warmup_ms = warmup_ms};
}

presence_reading_t presence_sensor_update(presence_sensor_t *sensor, bool present, bool read_ok, bool motion,
                                          uint32_t now_ms)
{
    const presence_reading_t no_sensor = {0};

    sensor->removed = sensor->removed || !present;
    if (sensor->removed) {
        sensor->last = no_sensor;
    } else if (!read_ok) {
        /* Not fed to the rules: unread is not the same as no motion. */
        sensor->last.arrived = false;
        if (now_ms - sensor->read_ms >= PRESENCE_SENSOR_GAP_MS) {
            sensor->last = no_sensor;
        }
    } else {
        /* Start the rules again after no sensor: the time not read would otherwise count as away. */
        if (!sensor->last.sensor) {
            presence_model_init(&sensor->model, sensor->away_ms, sensor->warmup_ms, now_ms);
        }
        const presence_update_t update = presence_model_update(&sensor->model, motion, now_ms);
        sensor->read_ms = now_ms;
        sensor->last =
            (presence_reading_t){.sensor = true, .motion = motion, .state = update.state, .arrived = update.arrived};
    }
    return sensor->last;
}
