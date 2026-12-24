// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * Wake the Mac screen: the same code runs on the device and in the desktop simulator.
 */

#include "esp_gsp.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Draw the screen's status line. The title is part of the scene.
 *
 * Call once, from the task that started GSP (Host: before polling). Keeps no state and no
 * reference to `ui`.
 *
 * @param ui Started GSP instance; borrowed.
 * @return ESP_GSP_OK; ESP_GSP_ERR_INVALID_ARG when `ui` is NULL; or the error of the GSP setter.
 */
esp_gsp_err_t app_wake_start(esp_gsp_handle_t ui);

#ifdef __cplusplus
}
#endif
