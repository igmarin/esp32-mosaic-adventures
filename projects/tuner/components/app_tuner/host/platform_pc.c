// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * Desktop simulator adapter: the real controller and tuner_model fed by a scripted loop
 * instead of the microphone.
 *
 * Every SCRIPT_STEP_MS the loop moves to the next state: silence, A flat by 12 cents, A in tune,
 * A sharp by 12 cents, the lowest string 4 cents sharp, the highest string 2 cents flat. The
 * frequencies follow the instrument selected on screen: A2, E2, E4 on guitar; A1, E1, G2 on bass
 * (a bass has no high E). The low and high strings get small offsets so every state draws a
 * different marker position.
 */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "app_tuner.h"
#include "gsp_sim_bridge.h"
#include "tuner_model.h"

/** Period of the scripted readings in ms, the device's reading rate (3072 frames at 48 kHz). */
#define READING_MS 64
/** Time spent in each scripted state, in ms. */
#define SCRIPT_STEP_MS 2000

/** One scripted state. */
typedef struct {
    int string;  /**< Which reference: -1 silence, 0 A, 1 lowest string, 2 highest string. */
    float cents; /**< Offset from the reference in cents. */
} script_step_t;

static const script_step_t SCRIPT[] = {
    {-1, 0.0f}, {0, -12.0f}, {0, 0.0f}, {0, 12.0f}, {1, 4.0f}, {2, -2.0f},
};

/** Number of states in one loop of the script. */
#define SCRIPT_STEPS (sizeof SCRIPT / sizeof SCRIPT[0])

/** Reference frequencies in Hz, indexed by tuner_instrument_t then script_step_t.string. */
static const float REFERENCE_HZ[2][3] = {
    {110.0f, 82.4069f, 329.6276f}, /* Guitar: A2, E2, E4. */
    {55.0f, 41.2034f, 97.9989f},   /* Bass: A1, E1, G2. */
};

/* The bridge ABI has no caller context. Everything runs on the bridge's polling thread. */
static struct {
    app_tuner_handle_t controller;
    void *timer;
    tuner_model_t model;
    unsigned ticks;          /**< Scripted readings so far. */
    unsigned loops_reported; /**< Script loops already reported on stderr. */
} backend;

/** GSP timer: compute the next scripted reading, run it through the model and show it. */
static void scripted_reading(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    (void)ctx;
    const unsigned elapsed_ms = backend.ticks++ * READING_MS;
    const unsigned step_index = elapsed_ms / SCRIPT_STEP_MS;
    const script_step_t step = SCRIPT[step_index % SCRIPT_STEPS];
    const tuner_instrument_t instrument = app_tuner_instrument(backend.controller);
    const unsigned loops = step_index / SCRIPT_STEPS;
    if (loops > backend.loops_reported) {
        /* A timed headless run is killed without deinit, so report after every loop as well. */
        backend.loops_reported = loops;
        fprintf(stderr, "tuner_backend: loop=%u, instrument=%s, last_error=%d\n", loops,
                instrument == TUNER_BASS ? "bass" : "guitar", (int)app_tuner_last_error(backend.controller));
    }
    float hz = 0.0f;
    if (step.string >= 0) {
        hz = REFERENCE_HZ[instrument][step.string] * powf(2.0f, step.cents / 1200.0f);
    }
    const tuner_view_t view = tuner_model_update(&backend.model, instrument, step.string >= 0, hz);
    app_tuner_show(backend.controller, &view);
}

/**
 * Bridge entry point: create the controller and start the scripted readings.
 *
 * Called once by the simulator bridge on its polling thread, before polling starts.
 *
 * @param ui Started GSP instance; borrowed, must outlive gsp_bridge_app_deinit().
 * @return ESP_GSP_OK; the error of app_tuner_create(); or ESP_GSP_ERR_NO_MEM when the reading
 *         timer cannot be created, in which case the controller is destroyed again.
 */
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    tuner_model_init(&backend.model);
    esp_gsp_err_t err = app_tuner_create(ui, &backend.controller);
    if (err != ESP_GSP_OK) {
        return err;
    }
    backend.timer = esp_gsp_timer_create(ui, READING_MS, scripted_reading, NULL);
    if (!backend.timer) {
        app_tuner_destroy(&backend.controller);
        return ESP_GSP_ERR_NO_MEM;
    }
    return ESP_GSP_OK;
}

/**
 * Bridge exit point: stop the readings, report the last GSP error and destroy the controller.
 *
 * Called once by the simulator bridge after polling has stopped. Prints
 * `tuner_backend: instrument=..., last_error=...` on stderr; failures are printed, not returned.
 * If the reading timer cannot be deleted, the controller is left alive rather than destroyed
 * under a timer that might still call it.
 *
 * @param ui The instance given to gsp_bridge_app_init().
 */
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    /* The bridge calls deinit after poll exits, so the timer should not fire again. If it cannot be
     * deleted anyway, keep the controller alive: a late reading must never see a destroyed one. */
    if (backend.timer) {
        const esp_gsp_err_t timer_err = esp_gsp_timer_delete(ui, backend.timer);
        if (timer_err != ESP_GSP_OK) {
            fprintf(stderr, "tuner_backend: reading timer not deleted (%d); controller kept\n", timer_err);
            return;
        }
        backend.timer = NULL;
    }
    if (backend.controller) {
        fprintf(stderr, "tuner_backend: instrument=%s, last_error=%d\n",
                app_tuner_instrument(backend.controller) == TUNER_BASS ? "bass" : "guitar",
                (int)app_tuner_last_error(backend.controller));
    }
    const esp_gsp_err_t err = app_tuner_destroy(&backend.controller);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "tuner_backend: cleanup failed (%d)\n", err);
    }
}
