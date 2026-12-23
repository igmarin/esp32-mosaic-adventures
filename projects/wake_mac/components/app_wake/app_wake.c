// SPDX-License-Identifier: Apache-2.0
#include "app_wake.h"

#include "bundle_gsp.h"
#include "wake_screen.h"

esp_gsp_err_t app_wake_start(esp_gsp_handle_t ui)
{
    if (!ui) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    return gsp_wake_status_set_text(ui, wake_screen_status_text());
}
