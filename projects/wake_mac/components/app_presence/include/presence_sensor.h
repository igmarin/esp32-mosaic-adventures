// SPDX-License-Identifier: Apache-2.0
#ifndef PRESENCE_SENSOR_H
#define PRESENCE_SENSOR_H

/**
 * @file
 * Turns the reads of the motion sensor into readings for the application, with the presence rules.
 *
 * Plain C using only the standard library and presence_model, so it builds on a development
 * machine without ESP-IDF. Call presence_sensor_update() once per poll with what the read gave.
 * It covers what presence_model cannot know: no module, a removed module and failed reads.
 * Times are milliseconds from a counter that may wrap around at UINT32_MAX. An instance is not
 * thread safe: use each one from a single task.
 */

#include <stdbool.h>
#include <stdint.h>

#include "presence_model.h"

/** Reads failing for this long since the last good one mean no sensor, in ms. */
#define PRESENCE_SENSOR_GAP_MS 1000u

/** What is known after one poll. Plain value, no ownership; all zeros means no sensor. */
typedef struct {
    bool sensor;            /**< false: no sensor, and every other field is false or zero. */
    bool motion;            /**< Level of the sensor at the last good read. */
    presence_state_t state; /**< State of the presence rules. Meaningless without a sensor. */
    bool arrived;           /**< true only in the reading whose motion ended an away period. */
} presence_reading_t;

/**
 * State of the sensor readings. Fill it only with presence_sensor_init(); the fields are private
 * to the implementation, except `removed`, which the caller may read.
 */
typedef struct {
    presence_model_t model;  /**< Presence rules; started by the first good read. */
    uint32_t away_ms;        /**< Time without motion before away. */
    uint32_t warmup_ms;      /**< Time after the first good read in which motion is ignored. */
    uint32_t read_ms;        /**< Time of the last good read. */
    presence_reading_t last; /**< Reading returned by the last update. */
    bool removed;            /**< true once the module was not there; never cleared. */
} presence_sensor_t;

/**
 * Check that a poll period and an away time give usable readings.
 *
 * Reads are further apart than the poll period, by the time the read and the caller take. A poll
 * period close to PRESENCE_SENSOR_GAP_MS would make a single failed read mean no sensor. Failed
 * reads can leave the rules without an update for longer than the gap, so an away time that short
 * would report an arrival with nobody gone.
 *
 * @param poll_ms Time between two reads.
 * @param away_ms Time without motion before away.
 * @return true when `poll_ms` is at most half of PRESENCE_SENSOR_GAP_MS and `away_ms` is at least twice it.
 */
bool presence_sensor_times_ok(uint32_t poll_ms, uint32_t away_ms);

/**
 * Start with no sensor. The presence rules start at the first good read.
 *
 * @param sensor    Instance to initialize. Must not be NULL.
 * @param away_ms   Time without motion before away, as in presence_model_init().
 * @param warmup_ms Time after the first good read in which motion is ignored; 0 for none.
 */
void presence_sensor_init(presence_sensor_t *sensor, uint32_t away_ms, uint32_t warmup_ms);

/**
 * Feed the result of one poll and get the reading.
 *
 * A module that is not there ends the sensor for this instance: from then on every reading is
 * "no sensor", whatever is passed, so a module put back needs a restart. A failed read is not
 * "no motion": the last reading is repeated, without the arrival, and after
 * PRESENCE_SENSOR_GAP_MS it becomes "no sensor". The next good read then starts the presence
 * rules again, warm-up included, so a gap is never followed by an arrival.
 *
 * @param sensor  Instance from presence_sensor_init(); updated.
 * @param present true while the module is in its slot.
 * @param read_ok true when the sensor was read; false also when there was nothing to read.
 * @param motion  Level of the sensor; ignored unless `read_ok`.
 * @param now_ms  Current value of the millisecond counter. Successive calls must not go back in
 *                time, and must be less than one wrap of the counter (about 49 days) apart.
 * @return The reading after this poll. The arrival is reported once and not kept.
 */
presence_reading_t presence_sensor_update(presence_sensor_t *sensor, bool present, bool read_ok, bool motion,
                                          uint32_t now_ms);

#endif
