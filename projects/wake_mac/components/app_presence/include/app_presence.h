// SPDX-License-Identifier: Apache-2.0
#ifndef APP_PRESENCE_H
#define APP_PRESENCE_H

/**
 * @file
 * Reads the motion sensor of the Interaction module in its own task and reports presence.
 *
 * The module's LEDs stay off and its buttons, light sensor and IR are not used.
 */

#include <stdint.h>

#include "esp_err.h"
#include "presence_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Time between reads of the sensor, in ms. Provisional until the sensor is measured (issue #27). */
#define APP_PRESENCE_POLL_MS_DEFAULT 100u

/**
 * Receives each reading, from the sensor task.
 *
 * Do not block: the next read waits for the return. `reading` is valid only during the call.
 */
typedef void (*app_presence_reading_cb_t)(const presence_reading_t *reading);

/** How to read the sensor. Start from APP_PRESENCE_CONFIG_DEFAULT(). */
typedef struct {
    uint32_t poll_ms;                     /**< Time between reads; at least one tick. 1 s or more with no sensor. */
    uint32_t away_ms;                     /**< Time without motion before away; longer than `poll_ms`. */
    uint32_t warmup_ms;                   /**< Time after the sensor starts in which motion is ignored. */
    app_presence_reading_cb_t on_reading; /**< Called after each read; NULL to only log. */
} app_presence_config_t;

/** The provisional times, and no callback. */
#define APP_PRESENCE_CONFIG_DEFAULT()                                                                                  \
    {                                                                                                                  \
        .poll_ms = APP_PRESENCE_POLL_MS_DEFAULT,                                                                       \
        .away_ms = PRESENCE_AWAY_MS_DEFAULT,                                                                           \
        .warmup_ms = PRESENCE_WARMUP_MS_DEFAULT,                                                                       \
    }

/**
 * Start the task that opens the Interaction module and reads its motion sensor.
 *
 * Call once, from one task, after the display is up: the module's power rail is shared with it
 * and the BSP does not lock it. Returns without waiting for the module, which is opened in the
 * task.
 *
 * The task logs one line when the motion level changes or the sensor is lost, and calls
 * `on_reading` after every read. When the module is missing, cannot be opened (any error, with
 * no retry) or is removed, it reports one reading with no sensor and ends: no more readings
 * come, and only a restart looks for the module again.
 *
 * @param config Copied; must not be NULL.
 * @return ESP_OK; ESP_ERR_INVALID_ARG for a NULL config or bad times; ESP_ERR_INVALID_STATE when
 *         already started; ESP_ERR_NO_MEM when the task cannot be created.
 */
esp_err_t app_presence_start(const app_presence_config_t *config);

#ifdef __cplusplus
}
#endif

#endif
