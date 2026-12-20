// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * Tuner screen controller: draws tuner_view_t values and owns the GUITAR/BASS tabs.
 *
 * The same controller runs on the device and in the desktop simulator. After create, the
 * controller calls GSP setters only on the GSP render task: app_tuner_show() only leaves the
 * latest view in a lock-free mailbox, and a 25 ms GSP timer applies it, sending only the values
 * that changed. That is why app_tuner_show() and app_tuner_instrument() may be called from any
 * task. Create, destroy and the GSP callbacks are not concurrent with each other.
 */

#include "esp_gsp.h"
#include "tuner_model.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque tuner screen controller. */
typedef struct app_tuner *app_tuner_handle_t;

/**
 * Create the controller, draw silence on GUITAR and start listening to the tabs.
 *
 * Call once from the task that started GSP (Host: before polling). The controller borrows
 * `ui`, claims its one application event callback and one GSP timer.
 *
 * @param ui         Started GSP instance; must outlive the controller.
 * @param out_handle Receives the controller, owned by the caller. Cleared on failure.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG for NULL arguments; ESP_GSP_ERR_NO_MEM when
 *         memory or the timer cannot be allocated; or the error of a GSP setter or registration.
 */
esp_gsp_err_t app_tuner_create(esp_gsp_handle_t ui, app_tuner_handle_t *out_handle);

/**
 * Hand a view to the screen. Callable from any task, not from an ISR; never blocks.
 *
 * The view is stored and drawn by the next timer tick (within 25 ms). A view not yet drawn
 * is replaced by a newer one. `vibrate` is ignored: the motor is not the screen's job.
 * A `string_index` outside the selected instrument's strings highlights nothing.
 *
 * @param handle Controller from app_tuner_create().
 * @param view   View from tuner_model_update(); copied before return.
 * @return ESP_GSP_OK when stored; ESP_GSP_ERR_INVALID_ARG for NULL arguments.
 */
esp_gsp_err_t app_tuner_show(app_tuner_handle_t handle, const tuner_view_t *view);

/**
 * Read the instrument selected by the tabs. Callable from any task.
 *
 * @param handle Controller from app_tuner_create(); must not be NULL.
 * @return TUNER_GUITAR at start, then the last tab tapped.
 */
tuner_instrument_t app_tuner_instrument(app_tuner_handle_t handle);

/**
 * Most recent error from a GSP setter or timer call made by the controller. Callable from
 * any task; meant for diagnostics such as the simulator's exit report.
 *
 * @param handle Controller from app_tuner_create(); must not be NULL.
 * @return ESP_GSP_OK when no call has failed since create.
 */
esp_gsp_err_t app_tuner_last_error(app_tuner_handle_t handle);

/**
 * Detach the callbacks, release the controller and clear `*handle`.
 *
 * Stop GSP event and timer dispatch first and keep `ui` alive; not callable from a GSP
 * callback or concurrently with app_tuner_show() or app_tuner_instrument().
 *
 * @param handle Controller slot; `*handle` may be NULL, which succeeds.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG when `handle` is NULL; or a GSP error, in which
 *         case `*handle` is kept so the call can be retried.
 */
esp_gsp_err_t app_tuner_destroy(app_tuner_handle_t *handle);

#ifdef __cplusplus
}
#endif
