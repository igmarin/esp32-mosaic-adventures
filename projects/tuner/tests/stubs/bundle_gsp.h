// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * The setters gspc generates from ui/main.json that app_tuner.c uses, for host tests.
 * The test that links the controller implements them.
 */

#include "esp_gsp.h"

/** Set the note label's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_tuner_note_set_text(esp_gsp_handle_t gsp, const char *text);
/** Set the octave label's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_tuner_octave_set_text(esp_gsp_handle_t gsp, const char *text);
/** Move the note label. @param gsp Instance. @param x New x in px. @return Call result. */
esp_gsp_err_t gsp_tuner_note_set_x(esp_gsp_handle_t gsp, int32_t x);
/** Move the octave label. @param gsp Instance. @param x New x in px. @return Call result. */
esp_gsp_err_t gsp_tuner_octave_set_x(esp_gsp_handle_t gsp, int32_t x);
/** Color the note label. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_tuner_note_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Color the octave label. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_tuner_octave_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Color the hint label. @param gsp Instance. @param rgb888 0xRRGGBB. @return Call result. */
esp_gsp_err_t gsp_tuner_hint_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888);
/** Set the cents label's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_tuner_cents_set_text(esp_gsp_handle_t gsp, const char *text);
/** Move the marker. @param gsp Instance. @param x New x in px. @return Call result. */
esp_gsp_err_t gsp_tuner_marker_set_x(esp_gsp_handle_t gsp, int32_t x);
/** Show or hide the marker. @param gsp Instance. @param visible New state. @return Call result. */
esp_gsp_err_t gsp_tuner_marker_set_visible(esp_gsp_handle_t gsp, bool visible);
/** Set the hint label's text. @param gsp Instance. @param text New text. @return Call result. */
esp_gsp_err_t gsp_tuner_hint_set_text(esp_gsp_handle_t gsp, const char *text);
