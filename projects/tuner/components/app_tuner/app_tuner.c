// SPDX-License-Identifier: Apache-2.0
#include "app_tuner.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "bundle_gsp.h"

/*
 * Threading. GSP setters may be called from any task; they queue the change and the render
 * task applies it before the next frame, in call order (esp_gsp.h, "State updates" and
 * "Component API"). app_tuner_create() draws the first frame from the calling task, before it
 * registers the event callback and the timer. After that, setters and the `shown` cache are
 * used only on the render task: in pick_instrument() (event callback) and in apply_tick()
 * (timer), so the cache needs no lock. Other tasks touch only two atomics: app_tuner_show()
 * writes `mailbox` and app_tuner_instrument() reads `instrument`.
 */

/** Period of the timer that draws the latest view, in ms. Readings arrive every 64 ms. */
#define APPLY_PERIOD_MS 25
/** Marker x at -50 cents. The marker is 16 px wide, so its center sits on the scale's left end. */
#define MARKER_X_MIN 32
/** Marker pixels per cent: the scale is 400 px for 100 cents. */
#define MARKER_PX_PER_CENT 4

/* Colors as 0xRRGGBB, matching ui/main.json. */
#define COLOR_TEXT 0xE6E9EE       /**< Note name when not in tune. */
#define COLOR_IN_TUNE 0x2FD16B    /**< Note name and hint when in tune. */
#define COLOR_OFF 0xFFB020        /**< TUNE UP / TUNE DOWN, and the highlighted string. */
#define COLOR_IDLE 0x6B7380       /**< "Play a string" and the unselected tab. */
#define COLOR_TAB_ON 0xFFFFFF     /**< Selected tab label. */
#define COLOR_STRING_OFF 0x59616D /**< Strings that are not the nearest one. */

/** shown_t.cents when no cents are shown. Outside -50..50, like CENTS_UNKNOWN. */
#define CENTS_BLANK 1000
/** shown_t.cents before the first draw, so the first draw always sends. */
#define CENTS_UNKNOWN 1001

/** Strings per instrument, lowest first, as in ui/main.json. */
#define GUITAR_STRINGS 6
#define BASS_STRINGS 4

/* Packed view in `mailbox`. Bit 31 marks a view not yet drawn; 0 means nothing new. */
#define PACK_FRESH (1u << 31)
#define PACK_LETTER_SHIFT 0  /* 7 bits: note letter 'A'..'G', 0 without a note. */
#define PACK_SHARP_SHIFT 7   /* 1 bit: note has '#'. */
#define PACK_CENTS_SHIFT 8   /* 7 bits: cents + 50, 0..100. */
#define PACK_HINT_SHIFT 15   /* 2 bits: tuner_hint_t. */
#define PACK_STRING_SHIFT 17 /* 3 bits: string_index + 1, 0..6. */

/** One string color setter, so a row can be addressed by index. */
typedef esp_gsp_err_t (*color_setter_t)(esp_gsp_handle_t, uint32_t);

static const color_setter_t GUITAR_STRING_COLOR[GUITAR_STRINGS] = {
    gsp_tuner_guitar_string_0_set_color_rgb888, gsp_tuner_guitar_string_1_set_color_rgb888,
    gsp_tuner_guitar_string_2_set_color_rgb888, gsp_tuner_guitar_string_3_set_color_rgb888,
    gsp_tuner_guitar_string_4_set_color_rgb888, gsp_tuner_guitar_string_5_set_color_rgb888,
};

static const color_setter_t BASS_STRING_COLOR[BASS_STRINGS] = {
    gsp_tuner_bass_string_0_set_color_rgb888,
    gsp_tuner_bass_string_1_set_color_rgb888,
    gsp_tuner_bass_string_2_set_color_rgb888,
    gsp_tuner_bass_string_3_set_color_rgb888,
};

/**
 * What the screen currently shows. Creating task during create, then render task only.
 * -1 / NONE values force the next send.
 */
typedef struct {
    int instrument; /**< tuner_instrument_t of the visible row and tab, -1 before the first draw. */
    int letter;     /**< Packed letter and sharp bit of the note text, -1 before the first draw. */
    int in_tune;    /**< 1 when the note is green, 0 when not, -1 before the first draw. */
    int cents;      /**< Cents text and marker position; CENTS_BLANK when blank, CENTS_UNKNOWN before the first draw. */
    int marker;     /**< 1 when the marker is visible, 0 when hidden, -1 before the first draw. */
    int hint;       /**< tuner_hint_t of the hint text, -1 before the first draw. */
    int lit;        /**< Highlighted string of the visible row, -1 for none. */
} shown_t;

/** Controller state behind app_tuner_handle_t. */
struct app_tuner {
    esp_gsp_handle_t ui;           /**< Borrowed GSP instance. */
    void *timer;                   /**< APPLY_PERIOD_MS timer running apply_tick(). */
    atomic_int instrument;         /**< tuner_instrument_t; written by the tab callback only. */
    atomic_uint_least32_t mailbox; /**< Latest packed view from app_tuner_show(), or 0. */
    atomic_int last_error;         /**< Most recent failed GSP call, or ESP_GSP_OK. */
    shown_t shown;                 /**< Creating task during create, then render task only. */
};

static void remember_error(struct app_tuner *state, esp_gsp_err_t err)
{
    if (err != ESP_GSP_OK) {
        atomic_store(&state->last_error, err);
    }
}

/**
 * Color one string of a row.
 *
 * @param state      Controller.
 * @param instrument Row to address.
 * @param index      String in that row; out-of-range values are ignored.
 * @param rgb888     Color as 0xRRGGBB.
 */
static void color_string(struct app_tuner *state, int instrument, int index, uint32_t rgb888)
{
    const color_setter_t *setters = instrument == TUNER_BASS ? BASS_STRING_COLOR : GUITAR_STRING_COLOR;
    const int count = instrument == TUNER_BASS ? BASS_STRINGS : GUITAR_STRINGS;
    if (index >= 0 && index < count) {
        remember_error(state, setters[index](state->ui, rgb888));
    }
}

/**
 * Move the highlight to `index` of the visible row, touching only the strings that change.
 *
 * @param state Controller; render task only.
 * @param index String to highlight, or -1 (or out of range) for none.
 */
static void highlight(struct app_tuner *state, int index)
{
    const int count = state->shown.instrument == TUNER_BASS ? BASS_STRINGS : GUITAR_STRINGS;
    if (index < 0 || index >= count) {
        index = -1;
    }
    if (index == state->shown.lit) {
        return;
    }
    color_string(state, state->shown.instrument, state->shown.lit, COLOR_STRING_OFF);
    color_string(state, state->shown.instrument, index, COLOR_OFF);
    state->shown.lit = index;
}

/**
 * Show the tab and string row of `instrument` and clear the highlight.
 * Creating task during create, then render task only.
 *
 * @param state      Controller.
 * @param instrument Instrument to show.
 */
static void show_instrument(struct app_tuner *state, tuner_instrument_t instrument)
{
    if (state->shown.instrument == (int)instrument) {
        return;
    }
    /* Clear the old row's highlight while it is still the visible row, so it comes back clean. */
    highlight(state, -1);
    const bool bass = instrument == TUNER_BASS;
    remember_error(state, gsp_tuner_guitar_row_set_visible(state->ui, !bass));
    remember_error(state, gsp_tuner_bass_row_set_visible(state->ui, bass));
    remember_error(state, gsp_tuner_guitar_selected_set_visible(state->ui, !bass));
    remember_error(state, gsp_tuner_bass_selected_set_visible(state->ui, bass));
    remember_error(state, gsp_tuner_guitar_label_set_color_rgb888(state->ui, bass ? COLOR_IDLE : COLOR_TAB_ON));
    remember_error(state, gsp_tuner_bass_label_set_color_rgb888(state->ui, bass ? COLOR_TAB_ON : COLOR_IDLE));
    state->shown.instrument = (int)instrument;
}

/**
 * Pack a view into a mailbox word.
 *
 * @param view View to pack; fields are clamped to the documented ranges.
 * @return Word with PACK_FRESH set.
 */
static uint32_t pack(const tuner_view_t *view)
{
    if (!view->has_note || view->note[0] < 'A' || view->note[0] > 'G') {
        return PACK_FRESH; /* Silence: letter 0, everything else neutral. */
    }
    int cents = view->cents < -50 ? -50 : view->cents > 50 ? 50 : view->cents;
    int string = view->string_index < -1 ? -1 : view->string_index > 5 ? 5 : view->string_index;
    return PACK_FRESH | (uint32_t)view->note[0] << PACK_LETTER_SHIFT |
           (uint32_t)(view->note[1] == '#') << PACK_SHARP_SHIFT | (uint32_t)(cents + 50) << PACK_CENTS_SHIFT |
           ((uint32_t)view->hint & 3u) << PACK_HINT_SHIFT | (uint32_t)(string + 1) << PACK_STRING_SHIFT;
}

/**
 * Draw a packed view, sending only the values that differ from what is shown.
 * Creating task during create, then render task only.
 *
 * @param state  Controller.
 * @param packed Word from pack().
 */
static void draw(struct app_tuner *state, uint32_t packed)
{
    const int letter = (int)(packed >> PACK_LETTER_SHIFT & 0x7Fu);
    const int sharp = (int)(packed >> PACK_SHARP_SHIFT & 1u);
    const bool has_note = letter != 0;
    const int cents = has_note ? (int)(packed >> PACK_CENTS_SHIFT & 0x7Fu) - 50 : CENTS_BLANK;
    const int hint = has_note ? (int)(packed >> PACK_HINT_SHIFT & 3u) : TUNER_HINT_NONE;
    const int string = has_note ? (int)(packed >> PACK_STRING_SHIFT & 7u) - 1 : -1;
    const int in_tune = hint == TUNER_HINT_IN_TUNE;

    const int note_key = letter | sharp << 7;
    if (note_key != state->shown.letter) {
        /* Silence sends a space: GSP draws an empty string as the missing-glyph "?" in this label. */
        char text[3] = {has_note ? (char)letter : ' ', sharp ? '#' : '\0', '\0'};
        remember_error(state, gsp_tuner_note_set_text(state->ui, text));
        state->shown.letter = note_key;
    }
    if (in_tune != state->shown.in_tune) {
        remember_error(state, gsp_tuner_note_set_color_rgb888(state->ui, in_tune ? COLOR_IN_TUNE : COLOR_TEXT));
        state->shown.in_tune = in_tune;
    }
    if (cents != state->shown.cents) {
        char text[16] = " "; /* A space for silence, as for the note label: GSP may draw "" as "?". */
        if (has_note) {
            snprintf(text, sizeof text, cents == 0 ? "0 cents" : "%+d cents", cents);
            remember_error(state, gsp_tuner_marker_set_x(state->ui, MARKER_X_MIN + (cents + 50) * MARKER_PX_PER_CENT));
        }
        remember_error(state, gsp_tuner_cents_set_text(state->ui, text));
        state->shown.cents = cents;
    }
    if ((int)has_note != state->shown.marker) {
        remember_error(state, gsp_tuner_marker_set_visible(state->ui, has_note));
        state->shown.marker = has_note;
    }
    if (hint != state->shown.hint) {
        static const char *const TEXT[] = {"Play a string", "TUNE UP", "TUNE DOWN", "IN TUNE"};
        static const uint32_t COLOR[] = {COLOR_IDLE, COLOR_OFF, COLOR_OFF, COLOR_IN_TUNE};
        remember_error(state, gsp_tuner_hint_set_text(state->ui, TEXT[hint]));
        remember_error(state, gsp_tuner_hint_set_color_rgb888(state->ui, COLOR[hint]));
        state->shown.hint = hint;
    }
    highlight(state, string);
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

/**
 * GSP event callback for the tabs. Switches the row and clears the highlight at once.
 *
 * A view still in the mailbox was computed for the old instrument and is dropped. A view the
 * audio task computes concurrently with the tap can still highlight a string of the new row
 * for one reading; the next reading uses the new instrument and corrects it.
 */
static void pick_instrument(esp_gsp_handle_t ui, const esp_gsp_event_t *event, void *ctx)
{
    (void)ui;
    struct app_tuner *state = ctx;
    tuner_instrument_t instrument;
    if (gsp_tuner_event_is_pick_guitar(event)) {
        instrument = TUNER_GUITAR;
    } else if (gsp_tuner_event_is_pick_bass(event)) {
        instrument = TUNER_BASS;
    } else {
        return;
    }
    atomic_store(&state->instrument, (int)instrument);
    atomic_store(&state->mailbox, 0);
    show_instrument(state, instrument);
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
    atomic_init(&state->instrument, TUNER_GUITAR);
    atomic_init(&state->mailbox, 0);
    atomic_init(&state->last_error, ESP_GSP_OK);
    state->shown = (shown_t){-1, -1, -1, CENTS_UNKNOWN, -1, -1, -1};
    show_instrument(state, TUNER_GUITAR);
    /* Every string starts dim: the cache cannot know what the scene was compiled with. */
    for (int i = 0; i < GUITAR_STRINGS; i++) {
        color_string(state, TUNER_GUITAR, i, COLOR_STRING_OFF);
    }
    for (int i = 0; i < BASS_STRINGS; i++) {
        color_string(state, TUNER_BASS, i, COLOR_STRING_OFF);
    }
    draw(state, PACK_FRESH);
    esp_gsp_err_t err = atomic_load(&state->last_error);
    if (err == ESP_GSP_OK) {
        /* Publish only a fully initialized context; dispatch may start now. */
        err = esp_gsp_on_event(ui, pick_instrument, state);
    }
    if (err == ESP_GSP_OK) {
        state->timer = esp_gsp_timer_create(ui, APPLY_PERIOD_MS, apply_tick, state);
        if (!state->timer) {
            esp_gsp_on_event(ui, NULL, NULL);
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
    atomic_store(&handle->mailbox, pack(view));
    return ESP_GSP_OK;
}

tuner_instrument_t app_tuner_instrument(app_tuner_handle_t handle)
{
    return (tuner_instrument_t)atomic_load(&handle->instrument);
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
    esp_gsp_err_t err = esp_gsp_on_event(state->ui, NULL, NULL);
    if (err != ESP_GSP_OK) {
        return err;
    }
    if (state->timer) {
        err = esp_gsp_timer_delete(state->ui, state->timer);
        if (err != ESP_GSP_OK) {
            return err;
        }
        state->timer = NULL;
    }
    free(state);
    *handle = NULL;
    return ESP_GSP_OK;
}
