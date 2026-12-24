// SPDX-License-Identifier: Apache-2.0
#ifndef PRESENCE_MODEL_H
#define PRESENCE_MODEL_H

/**
 * @file
 * Decides when someone arrived, from motion readings and time.
 *
 * Plain C using only the standard library, so it builds on a development machine
 * without ESP-IDF. Call presence_model_update() regularly with the level of the motion
 * sensor. Times are milliseconds from a counter that may wrap around at UINT32_MAX.
 * An instance is not thread safe: use each one from a single task.
 */

#include <stdbool.h>
#include <stdint.h>

/** Time without motion before away, in ms: 5 minutes. Provisional until the sensor is measured (issue #27). */
#define PRESENCE_AWAY_MS_DEFAULT (5u * 60u * 1000u)

/** Time after start in which motion is ignored, in ms. A provisional guess until the sensor is measured (issue #27). */
#define PRESENCE_WARMUP_MS_DEFAULT (60u * 1000u)

/** Whether someone is at the desk, as far as motion tells. */
typedef enum {
    PRESENCE_PRESENT, /**< Motion was seen within the away time, or the model has just started. */
    PRESENCE_AWAY,    /**< No motion for the away time. */
} presence_state_t;

/** Result of one update. Plain value, no ownership. */
typedef struct {
    presence_state_t state; /**< State after this update. */
    bool arrived;           /**< true only in the update whose motion ended an away period. */
} presence_update_t;

/**
 * State of the presence rules. Fill it only with presence_model_init(); the fields are private
 * to the implementation and are exposed so the caller can place it on a stack or in a struct.
 */
typedef struct {
    uint32_t away_ms;       /**< Time without motion before away. */
    uint32_t warmup_ms;     /**< Time after start in which motion is ignored. */
    uint32_t mark_ms;       /**< While warming up, the start; after that, where the away time counts from. */
    bool warming_up;        /**< true until the first update at or after the end of the warm-up. */
    presence_state_t state; /**< Current state. */
} presence_model_t;

/**
 * Start the model: present, and warming up.
 *
 * The away time counts from the end of the warm-up, so a start or restart is never an arrival,
 * even while the sensor still reads high.
 *
 * @param model     Instance to initialize. Must not be NULL.
 * @param away_ms   Time without motion before away. Must be longer than the time between updates.
 * @param warmup_ms Time after `now_ms` in which motion is ignored; 0 for none.
 * @param now_ms    Current value of the millisecond counter.
 */
void presence_model_init(presence_model_t *model, uint32_t away_ms, uint32_t warmup_ms, uint32_t now_ms);

/**
 * Feed one motion reading and get the state.
 *
 * The state is away once `away_ms` has passed since the last motion, including at exactly
 * `away_ms`. Motion while away is one arrival; more motion only restarts the away time.
 * The arrival is reported once and not kept: a caller that cannot act on it now drops it.
 *
 * @param model  Instance from presence_model_init(); updated.
 * @param motion Level of the motion sensor: true while it reports movement.
 * @param now_ms Current value of the millisecond counter. Successive calls must not go back in
 *               time, and must be less than one wrap of the counter (about 49 days) apart.
 * @return The state after this reading, and whether it was an arrival.
 */
presence_update_t presence_model_update(presence_model_t *model, bool motion, uint32_t now_ms);

#endif
