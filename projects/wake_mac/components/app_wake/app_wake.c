// SPDX-License-Identifier: Apache-2.0
#include "app_wake.h"

#include <stdatomic.h>
#include <stdint.h>

#include "bundle_gsp.h"

/*
 * Threading. app_wake_start() draws the first frame from the calling task, before it registers
 * the timer and the events. After that, setters and `shown` are used only on the render task.
 * Other tasks touch only atomics: app_wake_show() writes `status`, and app_wake_paused() and
 * app_wake_last_error() read `paused` and `last_error`.
 */

/** Period of the timer that draws changes, in ms. */
#define APPLY_PERIOD_MS 100

/** Bit of `shown` set while paused; wake_screen_pack() leaves it clear. */
#define SHOWN_PAUSED (1u << 31)

/** Value of `shown` after a draw that failed: it matches no status, so the next tick draws again. */
#define SHOWN_NONE UINT32_MAX

/* The single screen. */
static struct {
    esp_gsp_handle_t ui;          /**< Borrowed GSP instance. */
    app_wake_pair_cb_t on_pair;   /**< Pair button callback, or NULL. */
    void *ctx;                    /**< Passed to `on_pair`. */
    atomic_uint_least32_t status; /**< Latest packed status from app_wake_show(). */
    atomic_bool paused;           /**< Toggled by the pause button. */
    atomic_int last_error;        /**< Last error of a GSP setter or of a failed start's timer delete. */
    uint32_t shown;               /**< Packed status on screen, plus SHOWN_PAUSED, or SHOWN_NONE. */
    bool draw_failed;             /**< A setter failed in the current draw(). */
} screen_state;

/** Keep the error of a failed GSP setter for app_wake_last_error(). */
static void remember_error(esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        atomic_store(&screen_state.last_error, err);
        screen_state.draw_failed = true;
    }
}

/**
 * Send every value of the screen to GSP. Changes are rare, so nothing is compared. If a setter
 * fails, the next tick sends everything again, so the screen does not stay half updated.
 *
 * @param packed Packed status, plus SHOWN_PAUSED while paused.
 */
static void draw(uint32_t packed)
{
    const esp_gsp_handle_t ui = screen_state.ui;
    const wake_screen_t next = wake_screen_unpack(packed & ~SHOWN_PAUSED, (packed & SHOWN_PAUSED) != 0);

    screen_state.draw_failed = false;
    remember_error(gsp_wake_background_set_color_rgb888(ui, next.background));
    remember_error(gsp_wake_title_set_text(ui, next.title_text));
    remember_error(gsp_wake_title_set_color_rgb888(ui, next.title_color));
    remember_error(gsp_wake_link_set_text(ui, next.link_text));
    remember_error(gsp_wake_link_set_color_rgb888(ui, next.link_color));
    remember_error(gsp_wake_presence_set_text(ui, next.presence_text));
    remember_error(gsp_wake_presence_set_color_rgb888(ui, next.presence_color));
    remember_error(gsp_wake_notice_set_text(ui, next.notice_text));
    remember_error(gsp_wake_notice_set_color_rgb888(ui, next.notice_color));
    remember_error(gsp_wake_wake_set_text(ui, next.wake_text));
    remember_error(gsp_wake_wake_set_color_rgb888(ui, next.wake_color));
    remember_error(gsp_wake_pause_set_x(ui, next.pause_x));
    remember_error(gsp_wake_pause_set_color_rgb888(ui, next.button_color));
    remember_error(gsp_wake_pause_label_set_x(ui, next.pause_x));
    remember_error(gsp_wake_pause_label_set_text(ui, next.pause_text));
    remember_error(gsp_wake_pause_label_set_color_rgb888(ui, next.button_text_color));
    remember_error(gsp_wake_pair_set_visible(ui, next.pair_visible));
    remember_error(gsp_wake_pair_set_color_rgb888(ui, next.button_color));
    remember_error(gsp_wake_pair_label_set_visible(ui, next.pair_visible));
    remember_error(gsp_wake_pair_label_set_text(ui, next.pair_text));
    remember_error(gsp_wake_pair_label_set_color_rgb888(ui, next.button_text_color));
    screen_state.shown = screen_state.draw_failed ? SHOWN_NONE : packed;
}

/** The status and pause state to show now. */
static uint32_t wanted(void)
{
    return atomic_load(&screen_state.status) | (atomic_load(&screen_state.paused) ? SHOWN_PAUSED : 0u);
}

/** GSP timer: draw if the status or the pause state changed. Runs on the render task. */
static void apply_tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    (void)ctx;
    const uint32_t packed = wanted();
    if (packed != screen_state.shown) {
        draw(packed);
    }
}

/** GSP event callback: the two buttons. Runs on the render task. */
static void on_event(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *ctx)
{
    (void)ui;
    (void)ctx;
    if (gsp_wake_event_is_pause_tap(event)) {
        /* Only this task writes `paused`, so load and store need no exchange. */
        atomic_store(&screen_state.paused, !atomic_load(&screen_state.paused));
    } else if (gsp_wake_event_is_pair_tap(event) && screen_state.on_pair) {
        screen_state.on_pair(screen_state.ctx);
    }
}

esp_gsp_err_t app_wake_start(esp_gsp_handle_t ui, app_wake_pair_cb_t on_pair, void *ctx)
{
    if (!ui) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    screen_state.ui = ui;
    screen_state.on_pair = on_pair;
    screen_state.ctx = ctx;
    atomic_store(&screen_state.last_error, ESP_GSP_OK);
    draw(wanted());
    const esp_gsp_err_t draw_err = app_wake_last_error();
    if (draw_err != ESP_GSP_OK) {
        return draw_err;
    }
    void *const timer = esp_gsp_timer_create(ui, APPLY_PERIOD_MS, apply_tick, NULL);
    if (!timer) {
        return ESP_GSP_ERR_NO_MEM;
    }
    const esp_gsp_err_t event_err = esp_gsp_on_event(ui, on_event, NULL);
    if (event_err != ESP_GSP_OK) {
        /* A failed start leaves no timer behind. */
        const esp_gsp_err_t delete_err = esp_gsp_timer_delete(ui, timer);
        if (delete_err != ESP_GSP_OK) {
            /* The timer may still run draw(): touch only the atomic, not `draw_failed`. */
            atomic_store(&screen_state.last_error, delete_err);
        }
    }
    return event_err;
}

void app_wake_show(const wake_status_t *status)
{
    if (status) {
        atomic_store(&screen_state.status, wake_screen_pack(status));
    }
}

bool app_wake_paused(void)
{
    return atomic_load(&screen_state.paused);
}

esp_gsp_err_t app_wake_last_error(void)
{
    return atomic_load(&screen_state.last_error);
}
