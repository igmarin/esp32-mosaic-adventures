// SPDX-License-Identifier: Apache-2.0

#include "app_presence.h"

#include <stdbool.h>
#include <stddef.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mosaico_module_interact.h"
#include "mosaico_module_mgr.h"

static const char *TAG = "app_presence";

/** Task stack in bytes. */
#define STACK_BYTES 4096
/** Below the UI render and USB tasks: a late read costs nothing, the signal lasts far longer than a poll. */
#define PRIORITY 3
/** Reads after which the task logs its stack high-water mark once. */
#define STACK_REPORT_READS 100
/** Least time between reads with no sensor, in ms: the driver logs every read that fails. */
#define RETRY_MS 1000
/** How long the open waits for the module: more than the 2 s after which a failed identification is retried. */
#define DISCOVERY_MS 5000

/* main only logs a rejected configuration, so bad defaults must not build. */
_Static_assert(pdMS_TO_TICKS(APP_PRESENCE_POLL_MS_DEFAULT) > 0 &&
                   APP_PRESENCE_POLL_MS_DEFAULT <= PRESENCE_SENSOR_GAP_MS / 2 &&
                   PRESENCE_AWAY_MS_DEFAULT >= 2 * PRESENCE_SENSOR_GAP_MS,
               "the default times must pass app_presence_start()");

/** Written by app_presence_start() before the task exists, then only read by the task. */
static app_presence_config_t settings;

/**
 * @param slot Slot the module was claimed in.
 * @return true while the module manager still sees a module there.
 */
static bool module_present(mosaico_module_mgr_slot_t slot)
{
    mosaico_module_mgr_info_t info;
    return mosaico_module_mgr_get_info(slot, &info) == ESP_OK && info.presence == MOSAICO_MODULE_PRESENCE_PRESENT;
}

/**
 * Sensor task: open the module, then read it until it is gone.
 *
 * The task alone holds the module handle. It closes it and ends when the module is not there.
 *
 * @param arg Unused.
 */
static void presence_task(void *arg)
{
    (void)arg;
    mosaico_interact_config_t config = MOSAICO_INTERACT_DEFAULT_CONFIG();
    config.button_mode = MOSAICO_INTERACT_BUTTON_MODE_GPIO; /* The buttons are not used: no touch driver. */
    config.led_brightness = 0;
    config.discovery_timeout_ms = DISCOVERY_MS;
    mosaico_interact_handle_t module = NULL;
    mosaico_interact_info_t info = {0};
    esp_err_t err = mosaico_interact_open(&config, &module);
    if (err == ESP_OK) {
        err = mosaico_interact_get_info(module, &info);
    }
    const bool opened = err == ESP_OK;
    if (opened) {
        ESP_LOGI(TAG, "Interaction module in the %s slot", mosaico_module_mgr_slot_to_name(info.slot));
    } else {
        ESP_LOGE(TAG, "Interaction module not opened: %s", esp_err_to_name(err));
    }

    presence_sensor_t sensor;
    presence_sensor_init(&sensor, settings.away_ms, settings.warmup_ms);
    presence_reading_t logged = {0};
    unsigned reads = 0;
    do {
        const bool present = opened && module_present(info.slot);
        mosaico_interact_inputs_t inputs = {0};
        const bool read_ok = present && mosaico_interact_read_inputs(module, &inputs) == ESP_OK;
        const uint32_t now_ms = (uint32_t)(esp_timer_get_time() / 1000);
        const presence_reading_t reading =
            presence_sensor_update(&sensor, present, read_ok, inputs.motion_detected, now_ms);
        if (reading.sensor && (!logged.sensor || reading.motion != logged.motion)) {
            ESP_LOGI(TAG, "motion=%d", reading.motion);
        } else if (!reading.sensor && (logged.sensor || reads == 0)) {
            ESP_LOGW(TAG, "No sensor");
        }
        logged = reading;
        if (settings.on_reading != NULL) {
            settings.on_reading(&reading);
        }
        if (++reads == STACK_REPORT_READS) {
            ESP_LOGI(TAG, "stack high-water mark: %u of %u bytes free", (unsigned)uxTaskGetStackHighWaterMark(NULL),
                     STACK_BYTES);
        }
        vTaskDelay(pdMS_TO_TICKS(reading.sensor ? settings.poll_ms : RETRY_MS));
    } while (!sensor.removed);

    if (module != NULL) {
        err = mosaico_interact_close(module);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Interaction module not closed: %s", esp_err_to_name(err));
        }
    }
    vTaskDelete(NULL);
}

esp_err_t app_presence_start(const app_presence_config_t *config)
{
    static bool started;
    if (config == NULL || pdMS_TO_TICKS(config->poll_ms) == 0 ||
        !presence_sensor_times_ok(config->poll_ms, config->away_ms)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (started) {
        return ESP_ERR_INVALID_STATE;
    }
    settings = *config;
    if (xTaskCreate(presence_task, "presence", STACK_BYTES, NULL, PRIORITY, NULL) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    started = true;
    return ESP_OK;
}
