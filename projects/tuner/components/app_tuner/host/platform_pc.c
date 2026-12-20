// SPDX-License-Identifier: Apache-2.0
/**
 * @file
 * Desktop simulator adapter: the real controller and tuner_model fed by a scripted loop
 * instead of the microphone.
 *
 * Every SCRIPT_STEP_MS the loop moves to the next state: silence, A2 in tune (green), A2 flat by
 * 12 cents (yellow), A2 sharp by 40 cents (red), F#3 flat by 5 cents (a two-character note), the
 * bass's low E (E1) 8 cents sharp and the guitar's high E (E4) 2 cents flat. Every state with a
 * note has its own offset, so each draws a different marker position for the screenshot
 * scenario to wait on.
 */
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "app_tuner.h"
#include "gsp_sim_bridge.h"
#include "tuner_model.h"

/** Period of the scripted readings in ms, the device's reading rate (3072 frames at 48 kHz). */
#define READING_MS 64
/** Time spent in each scripted state, in ms. One loop (7 states) fits a 15 s headless run. */
#define SCRIPT_STEP_MS 1800

/** One scripted state. */
typedef struct {
    float hz;    /**< Reference frequency in Hz; 0 for silence. */
    float cents; /**< Offset from the reference in cents. */
} script_step_t;

static const script_step_t SCRIPT[] = {
    {0.0f, 0.0f},       /* Silence. */
    {110.0f, 0.0f},     /* A2 in tune: green. */
    {110.0f, -12.0f},   /* A2 flat, first quarter: yellow. */
    {110.0f, 40.0f},    /* A2 sharp, second quarter: red. */
    {184.9972f, -5.0f}, /* F#3, a two-character note: yellow. */
    {41.2034f, 8.0f},   /* E1, bass low E: yellow. */
    {329.6276f, -2.0f}, /* E4, guitar high E: green. */
};

/** Number of states in one loop of the script. */
#define SCRIPT_STEPS (sizeof SCRIPT / sizeof SCRIPT[0])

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
    const unsigned loops = step_index / SCRIPT_STEPS;
    if (loops > backend.loops_reported) {
        /* A timed headless run is killed without deinit, so report after every loop as well. */
        backend.loops_reported = loops;
        fprintf(stderr, "tuner_backend: loop=%u, last_error=%d\n", loops,
                (int)app_tuner_last_error(backend.controller));
    }
    const bool playing = step.hz > 0.0f;
    const float hz = playing ? step.hz * powf(2.0f, step.cents / 1200.0f) : 0.0f;
    const tuner_view_t view = tuner_model_update(&backend.model, playing, hz);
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
 * `tuner_backend: last_error=...` on stderr; failures are printed, not returned.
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
        fprintf(stderr, "tuner_backend: last_error=%d\n", (int)app_tuner_last_error(backend.controller));
    }
    const esp_gsp_err_t err = app_tuner_destroy(&backend.controller);
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "tuner_backend: cleanup failed (%d)\n", err);
    }
}
