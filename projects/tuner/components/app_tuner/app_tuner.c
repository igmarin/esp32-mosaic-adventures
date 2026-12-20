// SPDX-License-Identifier: Apache-2.0
#include "app_tuner.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "bundle_gsp.h"
#include "tuner_screen.h"

/*
 * Threading. GSP setters may be called from any task; they queue the change and the render
 * task applies it before the next frame, in call order (esp_gsp.h, "State updates" and
 * "Component API"). app_tuner_create() draws the first frame from the calling task, before it
 * registers the timer. After that, setters and the `shown` cache are used only on the render
 * task, in apply_tick() (timer), so the cache needs no lock. Other tasks touch only atomics:
 * app_tuner_show() writes `mailbox`. What each label shows comes from tuner_screen; this file
 * only sends it to GSP.
 */

/** Period of the timer that draws the latest view, in ms. Readings arrive every 64 ms. */
#define APPLY_PERIOD_MS 25

/* Colors as 0xRRGGBB, matching ui/main.json. */
#define COLOR_TEXT 0xE6E9EE    /**< Note and octave when not in tune. */
#define COLOR_IN_TUNE 0x2FD16B /**< Note, octave and hint when in tune. */
#define COLOR_OFF 0xFFB020     /**< TUNE UP / TUNE DOWN. */
#define COLOR_IDLE 0x6B7380    /**< "Play a string". */

/** Controller state behind app_tuner_handle_t. */
struct app_tuner {
    esp_gsp_handle_t ui;           /**< Borrowed GSP instance. */
    void *timer;                   /**< APPLY_PERIOD_MS timer running apply_tick(). */
    atomic_uint_least32_t mailbox; /**< Latest packed view from app_tuner_show(), or 0. */
    atomic_int last_error;         /**< Most recent failed GSP call, or ESP_GSP_OK. */
    bool drawn;                    /**< false until the first draw, which sends every value. */
    tuner_screen_t shown;          /**< What is on screen. Creating task during create, then render task only. */
};

static void remember_error(struct app_tuner *state, esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        atomic_store(&state->last_error, err);
    }
}

/**
 * Draw a packed view, sending only the values that differ from what is shown.
 * Creating task during create, then render task only.
 *
 * @param state  Controller.
 * @param packed Word from tuner_screen_pack().
 */
static void draw(struct app_tuner *state, uint32_t packed)
{
    const tuner_screen_t next = tuner_screen_unpack(packed);
    const tuner_screen_t *old = &state->shown;
    const bool all = !state->drawn;

    if (all || strcmp(next.note, old->note) != 0) {
        remember_error(state, gsp_tuner_note_set_text(state->ui, next.note));
    }
    if (all || strcmp(next.octave, old->octave) != 0) {
        remember_error(state, gsp_tuner_octave_set_text(state->ui, next.octave));
    }
    if (all || next.in_tune != old->in_tune) {
        const uint32_t color = next.in_tune ? COLOR_IN_TUNE : COLOR_TEXT;
        remember_error(state, gsp_tuner_note_set_color_rgb888(state->ui, color));
        remember_error(state, gsp_tuner_octave_set_color_rgb888(state->ui, color));
    }
    if (all || strcmp(next.cents, old->cents) != 0) {
        remember_error(state, gsp_tuner_cents_set_text(state->ui, next.cents));
    }
    if (all || next.marker_x != old->marker_x) {
        remember_error(state, gsp_tuner_marker_set_x(state->ui, next.marker_x));
    }
    if (all || next.has_note != old->has_note) {
        remember_error(state, gsp_tuner_marker_set_visible(state->ui, next.has_note));
    }
    if (all || next.hint != old->hint) {
        static const uint32_t COLOR[] = {COLOR_IDLE, COLOR_OFF, COLOR_OFF, COLOR_IN_TUNE};
        remember_error(state, gsp_tuner_hint_set_text(state->ui, tuner_screen_hint_text(next.hint)));
        remember_error(state, gsp_tuner_hint_set_color_rgb888(state->ui, COLOR[next.hint]));
    }
    state->shown = next;
    state->drawn = true;
}

/** GSP timer: draw the view left by app_tuner_show(), if any. Runs on the render task. */
static void apply_tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_tuner *state = ctx;
    const uint32_t packed = atomic_exchange(&state->mailbox, 0);
    if (packed != 0) {
        draw(state, packed);
    }
}

esp_gsp_err_t app_tuner_create(esp_gsp_handle_t ui, app_tuner_handle_t *out_handle)
{
    if (!out_handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out_handle = NULL;
    if (!ui) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_tuner *state = calloc(1, sizeof *state);
    if (!state) {
        return ESP_GSP_ERR_NO_MEM;
    }
    state->ui = ui;
    atomic_init(&state->mailbox, 0);
    atomic_init(&state->last_error, ESP_GSP_OK);
    draw(state, TUNER_SCREEN_FRESH);
    esp_gsp_err_t err = atomic_load(&state->last_error);
    if (err == ESP_GSP_OK) {
        /* Publish only a fully initialized context; dispatch may start now. */
        state->timer = esp_gsp_timer_create(ui, APPLY_PERIOD_MS, apply_tick, state);
        if (!state->timer) {
            err = ESP_GSP_ERR_NO_MEM;
        }
    }
    if (err != ESP_GSP_OK) {
        free(state);
        return err;
    }
    *out_handle = state;
    return ESP_GSP_OK;
}

esp_gsp_err_t app_tuner_show(app_tuner_handle_t handle, const tuner_view_t *view)
{
    if (!handle || !view) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    atomic_store(&handle->mailbox, tuner_screen_pack(view));
    return ESP_GSP_OK;
}

esp_gsp_err_t app_tuner_last_error(app_tuner_handle_t handle)
{
    return atomic_load(&handle->last_error);
}

esp_gsp_err_t app_tuner_destroy(app_tuner_handle_t *handle)
{
    if (!handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_tuner *state = *handle;
    if (!state) {
        return ESP_GSP_OK;
    }
    if (state->timer) {
        esp_gsp_err_t err = esp_gsp_timer_delete(state->ui, state->timer);
        if (err != ESP_GSP_OK) {
            return err;
        }
        state->timer = NULL;
    }
    free(state);
    *handle = NULL;
    return ESP_GSP_OK;
}
