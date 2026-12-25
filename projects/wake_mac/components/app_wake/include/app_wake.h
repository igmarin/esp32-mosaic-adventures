// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * Wake the Mac screen: the same code runs on the device and in the desktop simulator.
 *
 * There is one screen, so the controller is a single static instance that lives until reboot.
 * The application tells it what it knows with app_wake_show() and asks app_wake_paused()
 * before it sends a key. What the screen shows for a status is decided by wake_screen.h; this
 * controller only sends it to GSP, from a GSP timer on the render task.
 */

#include <stdbool.h>

#include "esp_gsp.h"
#include "wake_screen.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Called when the owner taps the pair button.
 *
 * Runs on the GSP render task: it must return quickly and must not block.
 *
 * @param ctx Pointer given to app_wake_start().
 */
typedef void (*app_wake_pair_cb_t)(void *ctx);

/**
 * Draw the status of all zeros (not paired, no sensor, never woken), not paused, and start the
 * timer and the button events that keep the screen current.
 *
 * Call once, from the task that started GSP (Host: before polling). It claims one GSP timer and
 * the application event callback of `ui`.
 *
 * @param ui      Started GSP instance; borrowed until reboot.
 * @param on_pair Called for each tap on the pair button; may be NULL, then taps do nothing.
 * @param ctx     Passed to `on_pair`; must stay valid until reboot.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG when `ui` is NULL; ESP_GSP_ERR_NO_MEM when the
 *         timer cannot be created; or the error of a GSP setter or of the event registration.
 */
esp_gsp_err_t app_wake_start(esp_gsp_handle_t ui, app_wake_pair_cb_t on_pair, void *ctx);

/**
 * Hand the current status to the screen. Callable from any task, not from an ISR; never blocks.
 *
 * The status is drawn within 100 ms. The screen does not count time itself: while `has_woken`
 * is true, call this at least once a minute so the time since the last wake stays right.
 *
 * @param status Status to show; copied before return. NULL is ignored.
 */
void app_wake_show(const wake_status_t *status);

/**
 * Whether the owner paused the app with the screen's button. Callable from any task.
 *
 * Nothing may be sent to the Mac while this is true. It is not stored: a restart resumes.
 *
 * @return true while paused.
 */
bool app_wake_paused(void);

/**
 * Most recent error from a GSP setter the controller called, or from deleting the timer of a
 * failed start. Callable from any task; meant for diagnostics such as the simulator's report.
 *
 * @return ESP_GSP_OK when none of these has failed since app_wake_start().
 */
esp_gsp_err_t app_wake_last_error(void);

#ifdef __cplusplus
}
#endif
