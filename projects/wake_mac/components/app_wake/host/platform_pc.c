// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * Desktop simulator adapter: the real screen code, with no sensor and no Bluetooth.
 */
#include <stdio.h>

#include "app_wake.h"
#include "gsp_sim_bridge.h"

/** Period of the report on stderr, in ms. A timed headless run is killed without deinit. */
#define REPORT_MS 5000

/* The bridge ABI has no caller context. Everything runs on the bridge's polling thread. */
static struct {
    void *timer;
    esp_gsp_err_t last_error; /**< Result of app_wake_start(). */
} backend;

/** GSP timer: report the last GSP error. */
static void report(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    (void)ctx;
    fprintf(stderr, "wake_mac_backend: last_error=%d\n", (int)backend.last_error);
}

/**
 * Bridge entry point: draw the screen and start the report timer.
 *
 * @param ui Started GSP instance; borrowed, must outlive gsp_bridge_app_deinit().
 * @return ESP_GSP_OK; the error of app_wake_start(); or ESP_GSP_ERR_NO_MEM when the report timer
 *         cannot be created.
 */
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    backend.last_error = app_wake_start(ui);
    if (backend.last_error != ESP_GSP_OK) {
        return backend.last_error;
    }
    backend.timer = esp_gsp_timer_create(ui, REPORT_MS, report, NULL);
    return backend.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}

/**
 * Bridge exit point: stop the report and print it one last time.
 *
 * @param ui The instance given to gsp_bridge_app_init().
 */
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if (backend.timer) {
        const esp_gsp_err_t err = esp_gsp_timer_delete(ui, backend.timer);
        if (err != ESP_GSP_OK) {
            fprintf(stderr, "wake_mac_backend: report timer not deleted (%d)\n", (int)err);
        }
        backend.timer = NULL;
    }
    fprintf(stderr, "wake_mac_backend: last_error=%d\n", (int)backend.last_error);
}
