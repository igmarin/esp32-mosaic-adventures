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
 * "Component API"). app_tuner_create() draws the first frame from the calling task, before
 * any timer exists. After that, setters and the `shown` cache are used only on the render
 * task, in apply_tick() (timer), so the cache needs no lock. The two sides share only
 * atomics: app_tuner_show() writes `mailbox`, and apply_tick() empties it. The timer
 * handle and `posted` belong to the task that calls app_tuner_show(): it alone creates the
 * timer when there is something to draw and deletes it in silence, so the render task has
 * no timer of ours to run while nothing is playing. What each label shows comes from
 * tuner_screen; this file only sends it to GSP.
 */

/** Period of the timer that draws the latest view, in ms. Readings arrive every 64 ms. */
#define APPLY_PERIOD_MS 25

/** Controller state behind app_tuner_handle_t. */
struct app_tuner {
    esp_gsp_handle_t ui;           /**< Borrowed GSP instance. */
    void *timer;                   /**< APPLY_PERIOD_MS timer running apply_tick(), or NULL. Show task only. */
    uint32_t posted;               /**< Packed view last put in the mailbox by app_tuner_show(). Show task only. */
    atomic_uint_least32_t mailbox; /**< Packed view still to draw, or 0. */
    atomic_int last_error;         /**< Most recent failed GSP call, or ESP_GSP_OK. */
    bool drawn;                    /**< false until the first draw, which sends every value. */
    tuner_screen_t shown;          /**< What is on screen. Creating task during create, then render task only. */
};

/** Keep `err` for app_tuner_last_error() unless it is ESP_GSP_OK. */
static void remember_error(struct app_tuner *state, esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        atomic_store(&state->last_error, err);
    }
}

/**
 * Take the result of one setter.
 *
 * @param state  Controller; a failure is kept in `last_error`.
 * @param err    What the setter returned.
 * @param all_ok Cleared on failure.
 * @return true when the value was accepted, so the cache may take it.
 */
static bool sent(struct app_tuner *state, esp_gsp_err_t err, bool *all_ok)
{
    remember_error(state, err);
    if (err != ESP_GSP_OK) {
        *all_ok = false;
        return false;
    }
    return true;
}

/**
 * Draw a packed view, sending only the values that differ from what is shown. The cache takes
 * a value only when its setter accepts it, so a failed one differs again at the next draw.
 * Creating task during create, then render task only.
 *
 * @param state  Controller.
 * @param packed Word from tuner_screen_pack().
 * @return true when every setter that was called accepted its value.
 */
static bool draw(struct app_tuner *state, uint32_t packed)
{
    const tuner_screen_t next = tuner_screen_unpack(packed);
    tuner_screen_t *shown = &state->shown;
    const bool all = !state->drawn;
    bool ok = true;

    if (all || strcmp(next.note, shown->note) != 0) {
        if (sent(state, gsp_tuner_note_set_text(state->ui, next.note), &ok)) {
            memcpy(shown->note, next.note, sizeof shown->note);
        }
    }
    if (all || strcmp(next.octave, shown->octave) != 0) {
        if (sent(state, gsp_tuner_octave_set_text(state->ui, next.octave), &ok)) {
            memcpy(shown->octave, next.octave, sizeof shown->octave);
        }
    }
    if (all || next.note_x != shown->note_x) {
        if (sent(state, gsp_tuner_note_set_x(state->ui, next.note_x), &ok)) {
            shown->note_x = next.note_x;
        }
    }
    if (all || next.octave_x != shown->octave_x) {
        if (sent(state, gsp_tuner_octave_set_x(state->ui, next.octave_x), &ok)) {
            shown->octave_x = next.octave_x;
        }
    }
    if (all || next.color != shown->color) {
        /* One cached color for three labels. If only some took it, no cached value is true:
         * UINT32_MAX matches no color, so the next draw sends all three, whatever it wants. */
        bool colored = true;
        (void)sent(state, gsp_tuner_note_set_color_rgb888(state->ui, next.color), &colored);
        (void)sent(state, gsp_tuner_octave_set_color_rgb888(state->ui, next.color), &colored);
        (void)sent(state, gsp_tuner_hint_set_color_rgb888(state->ui, next.color), &colored);
        shown->color = colored ? next.color : UINT32_MAX;
        ok = ok && colored;
    }
    if (all || strcmp(next.cents, shown->cents) != 0) {
        if (sent(state, gsp_tuner_cents_set_text(state->ui, next.cents), &ok)) {
            memcpy(shown->cents, next.cents, sizeof shown->cents);
        }
    }
    if (all || next.marker_x != shown->marker_x) {
        if (sent(state, gsp_tuner_marker_set_x(state->ui, next.marker_x), &ok)) {
            shown->marker_x = next.marker_x;
        }
    }
    if (all || next.has_note != shown->has_note) {
        if (sent(state, gsp_tuner_marker_set_visible(state->ui, next.has_note), &ok)) {
            shown->has_note = next.has_note;
        }
    }
    if (all || next.hint != shown->hint) {
        if (sent(state, gsp_tuner_hint_set_text(state->ui, tuner_screen_hint_text(next.hint)), &ok)) {
            shown->hint = next.hint;
        }
    }
    state->drawn = true;
    return ok;
}

/**
 * GSP timer: draw the view left by app_tuner_show(), if any. Runs on the render task.
 * A view that did not draw completely goes back to the mailbox for the next tick, unless
 * a newer one has arrived.
 */
static void apply_tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_tuner *state = ctx;
    const uint_least32_t packed = atomic_exchange(&state->mailbox, 0);
    if (packed != 0 && !draw(state, packed)) {
        uint_least32_t empty = 0;
        (void)atomic_compare_exchange_strong(&state->mailbox, &empty, packed);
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
    state->posted = TUNER_SCREEN_FRESH;
    if (!draw(state, TUNER_SCREEN_FRESH)) {
        const esp_gsp_err_t err = atomic_load(&state->last_error);
        /* No esp_gsp_flush() needed: no timer exists yet and setters copy their values,
         * so nothing GSP has queued points at `state`. */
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
    const uint32_t packed = tuner_screen_pack(view);
    if (packed != handle->posted) {
        handle->posted = packed;
        atomic_store(&handle->mailbox, packed);
    }
    if (atomic_load(&handle->mailbox) != 0) {
        if (!handle->timer) {
            handle->timer = esp_gsp_timer_create(handle->ui, APPLY_PERIOD_MS, apply_tick, handle);
            if (!handle->timer) {
                remember_error(handle, ESP_GSP_ERR_NO_MEM);
                return ESP_GSP_ERR_NO_MEM; /* The view stays in the mailbox for the next call. */
            }
        }
    } else if (packed == TUNER_SCREEN_FRESH && handle->timer) {
        /* Silence is on the screen. A tick already running may still put a failed view back;
         * the next call then finds it and creates the timer again. */
        const esp_gsp_err_t err = esp_gsp_timer_delete(handle->ui, handle->timer);
        if (err != ESP_GSP_OK) {
            remember_error(handle, err);
            return err;
        }
        handle->timer = NULL;
    }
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
