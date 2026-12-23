// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * Desktop simulator adapter: the real screen code fed by a scripted loop instead of the motion
 * sensor and the Bluetooth keyboard. The buttons work: pause toggles the screen's own state and a
 * tap on pair is reported on stderr.
 */
#include <stdio.h>

#include "app_wake.h"
#include "gsp_sim_bridge.h"

/** Time spent in each scripted state, in ms. One loop fits a 15 s headless run. */
#define SCRIPT_STEP_MS 1500

/** Steps between reports: the last one of a 15 s run follows a whole loop, with time to spare. */
#define REPORT_STEPS 3

/** The scripted states, shown in order and then again. The first is the screen at start. */
static const wake_status_t SCRIPT[] = {
    {WAKE_LINK_NOT_PAIRED, WAKE_PRESENCE_NO_SENSOR, false, 0},
    {WAKE_LINK_PAIRING, WAKE_PRESENCE_NO_SENSOR, false, 0},
    {WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, false, 0},
    {WAKE_LINK_CONNECTED, WAKE_PRESENCE_AWAY, false, 0},
    {WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, true, 0},
    {WAKE_LINK_DISCONNECTED, WAKE_PRESENCE_PRESENT, true, 5 * 60},
    {WAKE_LINK_DISCONNECTED, WAKE_PRESENCE_AWAY, true, 2 * 3600 + 15 * 60},
    {WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, true, 3 * 86400},
    {WAKE_LINK_NOT_PAIRED, WAKE_PRESENCE_AWAY, false, 0},
};

/** Number of states in one loop of the script. */
#define SCRIPT_STEPS (sizeof SCRIPT / sizeof SCRIPT[0])

/* The bridge ABI has no caller context. Everything runs on the bridge's polling thread. */
static struct {
    void *timer;
    unsigned steps; /**< Scripted states shown after the first. */
} backend;

/** Report the last GSP error on stderr. A timed headless run is killed without deinit. */
static void report(void)
{
    fprintf(stderr, "wake_mac_backend: last_error=%d\n", (int)app_wake_last_error());
}

/** GSP timer: show the next scripted state, and report every REPORT_STEPS steps. */
static void next_state(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    (void)ctx;
    if (++backend.steps % REPORT_STEPS == 0) {
        report();
    }
    app_wake_show(&SCRIPT[backend.steps % SCRIPT_STEPS]);
}

/** Pair button: there is no Bluetooth here, so only say that the tap arrived. */
static void pair(void *ctx)
{
    (void)ctx;
    fprintf(stderr, "wake_mac_backend: pair tapped\n");
}

/**
 * Bridge entry point: start the screen and the scripted states.
 *
 * @param ui Started GSP instance; borrowed, must outlive gsp_bridge_app_deinit().
 * @return ESP_GSP_OK; the error of app_wake_start(); or ESP_GSP_ERR_NO_MEM when the script
 *         timer cannot be created.
 */
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    const esp_gsp_err_t err = app_wake_start(ui, pair, NULL);
    if (err != ESP_GSP_OK) {
        return err;
    }
    app_wake_show(&SCRIPT[0]);
    backend.timer = esp_gsp_timer_create(ui, SCRIPT_STEP_MS, next_state, NULL);
    return backend.timer ? ESP_GSP_OK : ESP_GSP_ERR_NO_MEM;
}

/**
 * Bridge exit point: stop the script and report one last time.
 *
 * @param ui The instance given to gsp_bridge_app_init().
 */
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    if (backend.timer) {
        const esp_gsp_err_t err = esp_gsp_timer_delete(ui, backend.timer);
        if (err != ESP_GSP_OK) {
            fprintf(stderr, "wake_mac_backend: script timer not deleted (%d)\n", (int)err);
        }
        backend.timer = NULL;
    }
    report();
}
