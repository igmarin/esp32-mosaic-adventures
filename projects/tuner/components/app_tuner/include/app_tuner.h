// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * Tuner screen controller: draws tuner_view_t values on the chromatic tuner screen.
 *
 * The same controller runs on the device and in the desktop simulator. After create, the
 * controller calls GSP setters only on the GSP render task: app_tuner_show() only leaves the
 * latest view in a lock-free mailbox, and a 25 ms GSP timer applies it, sending only the values
 * that changed. The timer exists only while there is something to draw: app_tuner_show()
 * creates it and, once silence is on the screen, deletes it. app_tuner_show() may be called
 * from any task, but from one task at a time. Create, destroy and app_tuner_show() are not
 * concurrent with each other. What each label shows is decided by tuner_screen.h; this
 * controller only sends it to GSP.
 */

#include "esp_gsp.h"
#include "tuner_model.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Opaque tuner screen controller. */
typedef struct app_tuner *app_tuner_handle_t;

/**
 * Create the controller and draw silence.
 *
 * Call once from the task that started GSP (Host: before polling). The controller borrows
 * `ui` and uses at most one GSP timer, only while there is something to draw; it does not
 * use the application event callback.
 *
 * @param ui         Started GSP instance; must outlive the controller.
 * @param out_handle Receives the controller, owned by the caller. Cleared on failure.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG for NULL arguments; ESP_GSP_ERR_NO_MEM when
 *         memory cannot be allocated; or the error of a GSP setter.
 */
esp_gsp_err_t app_tuner_create(esp_gsp_handle_t ui, app_tuner_handle_t *out_handle);

/**
 * Hand a view to the screen. Callable from any task, one at a time, not from an ISR. It calls
 * no setter; it may create or delete the draw timer.
 *
 * A new view is stored and drawn by the next timer tick (within 25 ms). A view not yet drawn
 * is replaced by a newer one. A value whose setter fails is sent again every tick until it is
 * accepted. The timer is deleted by the first silent call that finds silence already drawn, so
 * call this for every reading; if the calls stop, the timer keeps running. `vibrate` is
 * ignored: the motor is not the screen's job. The octave is drawn as one digit, clamped to 0..9.
 *
 * @param handle Controller from app_tuner_create().
 * @param view   View from tuner_model_update(); copied before return.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG for NULL arguments; ESP_GSP_ERR_NO_MEM when the
 *         timer cannot be created, in which case the next call tries again; or the error of
 *         deleting the timer, which the next silent call retries.
 */
esp_gsp_err_t app_tuner_show(app_tuner_handle_t handle, const tuner_view_t *view);

/**
 * Most recent error from a GSP setter, or from creating or deleting the draw timer in
 * app_tuner_show(). An error from app_tuner_destroy() is only returned by it. Callable from
 * any task; meant for diagnostics such as the simulator's exit report.
 *
 * @param handle Controller from app_tuner_create(); must not be NULL.
 * @return ESP_GSP_OK when no such call has failed since create.
 */
esp_gsp_err_t app_tuner_last_error(app_tuner_handle_t handle);

/**
 * Delete the timer, release the controller and clear `*handle`.
 *
 * Stop GSP timer dispatch first and keep `ui` alive; not callable from a GSP callback or
 * concurrently with app_tuner_show().
 *
 * @param handle Controller slot; `*handle` may be NULL, which succeeds.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG when `handle` is NULL; or a GSP error, in which
 *         case `*handle` is kept so the call can be retried.
 */
esp_gsp_err_t app_tuner_destroy(app_tuner_handle_t *handle);

#ifdef __cplusplus
}
#endif
