// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * The part of ESP-GSP that the apps' screen controllers use, for the host tests. A test of
 * another screen controller adds what it needs here. A test that links a controller implements
 * the functions it calls. Real behavior is documented in the component's own esp_gsp.h.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Error code of a GSP call. */
typedef int esp_gsp_err_t;

/** Success. */
#define ESP_GSP_OK 0
/** Out of memory or capacity. */
#define ESP_GSP_ERR_NO_MEM 0x101
/** Invalid argument. */
#define ESP_GSP_ERR_INVALID_ARG 0x102
/** The command queue stayed full. */
#define ESP_GSP_ERR_TIMEOUT 0x107

/** GSP instance. */
typedef struct esp_gsp *esp_gsp_handle_t;

/** Periodic callback on the render task. */
typedef void (*esp_gsp_timer_cb_t)(esp_gsp_handle_t gsp, void *user_ctx);

/**
 * Register a periodic callback.
 *
 * @param gsp       Instance.
 * @param period_ms Period in ms.
 * @param cb        Callback.
 * @param user_ctx  Passed to the callback.
 * @return Timer handle, or NULL on failure.
 */
void *esp_gsp_timer_create(esp_gsp_handle_t gsp, uint32_t period_ms, esp_gsp_timer_cb_t cb, void *user_ctx);

/**
 * Delete a timer.
 *
 * @param gsp   Instance.
 * @param timer Handle from esp_gsp_timer_create().
 * @return ESP_GSP_OK or an error.
 */
esp_gsp_err_t esp_gsp_timer_delete(esp_gsp_handle_t gsp, void *timer);

/** Kind of a UI event. */
typedef enum {
    ESP_GSP_EVENT_CALL = 0,      /**< A `callback` action of the scene fired. */
    ESP_GSP_EVENT_SCENE_CHANGED, /**< Navigation settled. */
} esp_gsp_event_type_t;

/** A UI event; only the fields the generated predicates read. */
typedef struct {
    esp_gsp_event_type_t type; /**< Kind of the event. */
    uint16_t action_id;        /**< Id of the callback, for ESP_GSP_EVENT_CALL. */
    uint16_t scene_id;         /**< Scene on screen. */
} esp_gsp_event_t;

/** Event callback on the render task. */
typedef void (*esp_gsp_event_cb_t)(esp_gsp_handle_t gsp, const esp_gsp_event_t *event, void *user_ctx);

/**
 * Register the application's event callback.
 *
 * @param gsp      Instance.
 * @param cb       Callback.
 * @param user_ctx Passed to the callback.
 * @return ESP_GSP_OK or an error.
 */
esp_gsp_err_t esp_gsp_on_event(esp_gsp_handle_t gsp, esp_gsp_event_cb_t cb, void *user_ctx);
