// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * The setters and event predicates gspc generates from ui/main.json that app_wake.c uses, for
 * host tests. The test that links the controller implements the setters.
 */

#include "esp_gsp.h"

/** Action id of the pair button's `pair_tap` callback. */
#define GSP_ACT_ID_PAIR_TAP 0
/** Action id of the pause button's `pause_tap` callback. */
#define GSP_ACT_ID_PAUSE_TAP 1

/** Whether the event is a tap on pair. @param event Event, or NULL. @return true for `pair_tap`. */
static inline bool gsp_wake_event_is_pair_tap(const esp_gsp_event_t *event)
{
    return event != NULL && event->type == ESP_GSP_EVENT_CALL && event->scene_id == 0 &&
           event->action_id == GSP_ACT_ID_PAIR_TAP;
}

/** Whether the event is a tap on pause. @param event Event, or NULL. @return true for `pause_tap`. */
static inline bool gsp_wake_event_is_pause_tap(const esp_gsp_event_t *event)
{
    return event != NULL && event->type == ESP_GSP_EVENT_CALL && event->scene_id == 0 &&
           event->action_id == GSP_ACT_ID_PAUSE_TAP;
}

/** Color the background. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_background_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Set the title's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_title_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the title. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_title_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Set the connection's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_link_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the connection. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_link_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Set the presence's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_presence_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the presence. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_presence_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Set the notice's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_notice_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the notice. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_notice_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Set the last wake's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_wake_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the last wake. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_wake_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Move the pause button. @param gsp Instance. @param x New x in px. @return Call result. */
esp_gsp_err_t gsp_wake_pause_set_x(esp_gsp_handle_t gsp, int32_t x);
/** Color the pause button. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_pause_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Move the pause label. @param gsp Instance. @param x New x in px. @return Call result. */
esp_gsp_err_t gsp_wake_pause_label_set_x(esp_gsp_handle_t gsp, int32_t x);
/** Set the pause label's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_pause_label_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the pause label. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_pause_label_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Show or hide the pair button. @param gsp Instance. @param visible New state. @return Call result. */
esp_gsp_err_t gsp_wake_pair_set_visible(esp_gsp_handle_t gsp, bool visible);
/** Color the pair button. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_pair_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Show or hide the pair label. @param gsp Instance. @param visible New state. @return Call result. */
esp_gsp_err_t gsp_wake_pair_label_set_visible(esp_gsp_handle_t gsp, bool visible);
/** Set the pair label's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_wake_pair_label_set_text(esp_gsp_handle_t gsp, const char *text);
/** Color the pair label. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_wake_pair_label_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
