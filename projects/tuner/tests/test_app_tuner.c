// SPDX-License-Identifier: Apache-2.0
// Unit tests for the app_tuner controller against a fake GSP. Run with: make -C projects/tuner/tests

#include "app_tuner.h"
#include "bundle_gsp.h"
#include "check.h"
#include "tuner_screen.h"

#include <stdio.h>
#include <string.h>

/** The setters of the fake scene. */
typedef enum {
    NOTE_TEXT,
    OCTAVE_TEXT,
    NOTE_X,
    OCTAVE_X,
    NOTE_COLOR,
    OCTAVE_COLOR,
    HINT_COLOR,
    CENTS_TEXT,
    MARKER_X,
    MARKER_VISIBLE,
    HINT_TEXT,
    SETTERS,
} setter_t;

/** The fake GSP: what was asked of it and what it should answer. */
static struct {
    int calls[SETTERS];        /**< Calls of each setter since the last forget(). */
    bool fails[SETTERS];       /**< Setters that answer ESP_GSP_ERR_TIMEOUT. */
    char note[3];              /**< Last note text accepted. */
    esp_gsp_timer_cb_t tick;   /**< Callback of the live timer, or NULL. */
    void *tick_ctx;            /**< Context of the live timer. */
    int created;               /**< Timers created. */
    bool create_fails;         /**< esp_gsp_timer_create() returns NULL. */
    bool delete_fails;         /**< esp_gsp_timer_delete() fails. */
    void (*during_note)(void); /**< Run once from the note setter: something happening mid draw. */
} fake;

static int timer_token;
static app_tuner_handle_t tuner;

static esp_gsp_err_t answer(setter_t setter)
{
    fake.calls[setter]++;
    return fake.fails[setter] ? ESP_GSP_ERR_TIMEOUT : ESP_GSP_OK;
}

esp_gsp_err_t gsp_tuner_note_set_text(esp_gsp_handle_t gsp, const char *text)
{
    (void)gsp;
    if (fake.during_note != NULL) {
        void (*const hook)(void) = fake.during_note;
        fake.during_note = NULL;
        hook();
    }
    const esp_gsp_err_t err = answer(NOTE_TEXT);
    if (err == ESP_GSP_OK) {
        snprintf(fake.note, sizeof fake.note, "%s", text);
    }
    return err;
}

esp_gsp_err_t gsp_tuner_octave_set_text(esp_gsp_handle_t gsp, const char *text)
{
    (void)gsp;
    (void)text;
    return answer(OCTAVE_TEXT);
}

esp_gsp_err_t gsp_tuner_note_set_x(esp_gsp_handle_t gsp, int32_t x)
{
    (void)gsp;
    (void)x;
    return answer(NOTE_X);
}

esp_gsp_err_t gsp_tuner_octave_set_x(esp_gsp_handle_t gsp, int32_t x)
{
    (void)gsp;
    (void)x;
    return answer(OCTAVE_X);
}

esp_gsp_err_t gsp_tuner_note_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    (void)gsp;
    (void)rgb888;
    return answer(NOTE_COLOR);
}

esp_gsp_err_t gsp_tuner_octave_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    (void)gsp;
    (void)rgb888;
    return answer(OCTAVE_COLOR);
}

esp_gsp_err_t gsp_tuner_hint_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    (void)gsp;
    (void)rgb888;
    return answer(HINT_COLOR);
}

esp_gsp_err_t gsp_tuner_cents_set_text(esp_gsp_handle_t gsp, const char *text)
{
    (void)gsp;
    (void)text;
    return answer(CENTS_TEXT);
}

esp_gsp_err_t gsp_tuner_marker_set_x(esp_gsp_handle_t gsp, int32_t x)
{
    (void)gsp;
    (void)x;
    return answer(MARKER_X);
}

esp_gsp_err_t gsp_tuner_marker_set_visible(esp_gsp_handle_t gsp, bool visible)
{
    (void)gsp;
    (void)visible;
    return answer(MARKER_VISIBLE);
}

esp_gsp_err_t gsp_tuner_hint_set_text(esp_gsp_handle_t gsp, const char *text)
{
    (void)gsp;
    (void)text;
    return answer(HINT_TEXT);
}

void *esp_gsp_timer_create(esp_gsp_handle_t gsp, uint32_t period_ms, esp_gsp_timer_cb_t cb, void *user_ctx)
{
    (void)gsp;
    (void)period_ms;
    if (fake.create_fails) {
        return NULL;
    }
    CHECK(fake.tick == NULL); /* The controller never holds two timers. */
    fake.tick = cb;
    fake.tick_ctx = user_ctx;
    fake.created++;
    return &timer_token;
}

esp_gsp_err_t esp_gsp_timer_delete(esp_gsp_handle_t gsp, void *timer)
{
    (void)gsp;
    CHECK(timer == &timer_token && fake.tick != NULL);
    if (fake.delete_fails) {
        return ESP_GSP_ERR_TIMEOUT;
    }
    fake.tick = NULL;
    return ESP_GSP_OK;
}

/** Fire the timer once, as the render task would. */
static void tick(void)
{
    CHECK(fake.tick != NULL);
    fake.tick(NULL, fake.tick_ctx);
}

/** Reset the call counts. */
static void forget(void)
{
    memset(fake.calls, 0, sizeof fake.calls);
}

/** Calls of all setters since the last forget(). */
static int total_calls(void)
{
    int total = 0;
    for (int i = 0; i < SETTERS; i++) {
        total += fake.calls[i];
    }
    return total;
}

/** A view of a note in octave 2 that is in tune. */
static tuner_view_t note_view(const char *name)
{
    tuner_view_t view = {.has_note = true, .octave = 2, .hint = TUNER_HINT_IN_TUNE};
    snprintf(view.note, sizeof view.note, "%s", name);
    return view;
}

/** Show a note. */
static esp_gsp_err_t show_note(const char *name)
{
    const tuner_view_t view = note_view(name);
    return app_tuner_show(tuner, &view);
}

/** Show silence. */
static esp_gsp_err_t show_silence(void)
{
    const tuner_view_t view = {.octave = -1};
    return app_tuner_show(tuner, &view);
}

/** A new fake and a new controller showing silence. */
static void start(void)
{
    memset(&fake, 0, sizeof fake);
    CHECK(app_tuner_create((esp_gsp_handle_t)&fake, &tuner) == ESP_GSP_OK && tuner != NULL);
}

static void finish(void)
{
    fake.delete_fails = false;
    CHECK(app_tuner_destroy(&tuner) == ESP_GSP_OK && tuner == NULL);
    CHECK(fake.tick == NULL);
}

/** Create draws every value once and starts no timer; silence never starts one. */
static void test_silence_has_no_timer(void)
{
    start();
    CHECK(total_calls() == SETTERS && fake.created == 0);
    forget();
    for (int i = 0; i < 5; i++) {
        CHECK(show_silence() == ESP_GSP_OK);
    }
    CHECK(total_calls() == 0 && fake.created == 0);
    finish();
}

/** A note starts one timer that draws it; after silence is drawn the timer goes away. */
static void test_timer_lives_with_the_note(void)
{
    start();
    forget();
    CHECK(show_note("A") == ESP_GSP_OK);
    CHECK(fake.created == 1 && total_calls() == 0); /* Drawn by the render task, not by show(). */
    tick();
    CHECK(strcmp(fake.note, "A") == 0);

    forget();
    CHECK(show_note("A") == ESP_GSP_OK);
    tick();
    CHECK(total_calls() == 0 && fake.created == 1 && fake.tick != NULL);

    CHECK(show_silence() == ESP_GSP_OK);
    CHECK(fake.tick != NULL); /* Silence is not on the screen yet. */
    tick();
    CHECK(strcmp(fake.note, " ") == 0);
    CHECK(show_silence() == ESP_GSP_OK);
    CHECK(fake.tick == NULL);

    CHECK(show_note("E") == ESP_GSP_OK);
    CHECK(fake.created == 2);
    finish(); /* Destroy with a live timer deletes it. */
}

/** A value whose setter failed is sent again; the ones that were accepted are not. */
static void test_failed_value_is_sent_again(void)
{
    start();
    CHECK(show_note("A") == ESP_GSP_OK);
    tick();
    forget();
    fake.fails[NOTE_TEXT] = true;
    CHECK(show_note("E") == ESP_GSP_OK);
    tick();
    CHECK(app_tuner_last_error(tuner) == ESP_GSP_ERR_TIMEOUT);
    CHECK(strcmp(fake.note, "A") == 0 && fake.calls[NOTE_X] == 1);

    fake.fails[NOTE_TEXT] = false;
    forget();
    tick(); /* No new reading is needed. */
    CHECK(strcmp(fake.note, "E") == 0 && total_calls() == 1);
    forget();
    tick();
    CHECK(total_calls() == 0);
    finish();
}

/** The three labels share one cached color, so one failure sends all three again. */
static void test_failed_color_is_sent_again(void)
{
    for (int failing = NOTE_COLOR; failing <= HINT_COLOR; failing++) {
        start();
        forget();
        fake.fails[failing] = true;
        CHECK(show_note("A") == ESP_GSP_OK);
        tick();
        CHECK(fake.calls[NOTE_COLOR] == 1 && fake.calls[OCTAVE_COLOR] == 1 && fake.calls[HINT_COLOR] == 1);
        fake.fails[failing] = false;
        forget();
        tick();
        CHECK(fake.calls[NOTE_COLOR] == 1 && fake.calls[OCTAVE_COLOR] == 1 && fake.calls[HINT_COLOR] == 1);
        CHECK(total_calls() == 3);
        finish();
    }
}

/**
 * A color that only some labels took is not remembered as the old one: a next view in that old
 * color must still repaint them.
 */
static void test_partial_color_is_not_cached_as_old(void)
{
    start();
    fake.fails[HINT_COLOR] = true;
    CHECK(show_note("A") == ESP_GSP_OK);
    tick(); /* Note and octave turned green; the hint stayed gray. */
    fake.fails[HINT_COLOR] = false;
    CHECK(show_silence() == ESP_GSP_OK);
    forget();
    tick();
    CHECK(fake.calls[NOTE_COLOR] == 1 && fake.calls[OCTAVE_COLOR] == 1 && fake.calls[HINT_COLOR] == 1);
    finish();
}

/** Every other value is retried too. */
static void test_every_failed_value_is_sent_again(void)
{
    const setter_t single[] = {OCTAVE_TEXT, NOTE_X,    OCTAVE_X,       CENTS_TEXT,
                               MARKER_X,    HINT_TEXT, MARKER_VISIBLE, NOTE_TEXT};
    for (size_t i = 0; i < sizeof single / sizeof single[0]; i++) {
        start();
        fake.fails[single[i]] = true;
        /* 12 cents sharp, so the marker and cents text change from silence too. */
        tuner_view_t view = note_view("A");
        view.cents = 12;
        view.hint = TUNER_HINT_DOWN;
        CHECK(app_tuner_show(tuner, &view) == ESP_GSP_OK);
        tick();
        fake.fails[single[i]] = false;
        forget();
        tick();
        CHECK(fake.calls[single[i]] == 1 && total_calls() == 1);
        finish();
    }
}

static void show_e(void)
{
    CHECK(show_note("E") == ESP_GSP_OK);
}

/** A newer view that arrives while a failing draw runs is not replaced by the retry. */
static void test_retry_keeps_the_newer_view(void)
{
    start();
    fake.fails[CENTS_TEXT] = true;
    fake.during_note = show_e;
    CHECK(show_note("A") == ESP_GSP_OK);
    tick();
    fake.fails[CENTS_TEXT] = false;
    tick();
    CHECK(strcmp(fake.note, "E") == 0);
    finish();
}

static void show_silent(void)
{
    CHECK(show_silence() == ESP_GSP_OK);
}

/**
 * Silence may delete the timer while its draw is still running and about to fail. The view goes
 * back to the mailbox, so the next call starts a timer again and the value arrives.
 */
static void test_failed_draw_after_timer_delete(void)
{
    start();
    CHECK(show_note("A") == ESP_GSP_OK);
    tick();
    CHECK(show_silence() == ESP_GSP_OK);
    fake.fails[CENTS_TEXT] = true;
    fake.during_note = show_silent;
    tick();
    CHECK(fake.tick == NULL);
    fake.fails[CENTS_TEXT] = false;
    CHECK(show_silence() == ESP_GSP_OK);
    CHECK(fake.created == 2);
    forget();
    tick();
    CHECK(fake.calls[CENTS_TEXT] == 1 && total_calls() == 1);
    CHECK(show_silence() == ESP_GSP_OK);
    CHECK(fake.tick == NULL);
    finish();
}

/** A timer that cannot be created is reported, and the next reading tries again. */
static void test_timer_create_failure(void)
{
    start();
    fake.create_fails = true;
    CHECK(show_note("A") == ESP_GSP_ERR_NO_MEM);
    CHECK(app_tuner_last_error(tuner) == ESP_GSP_ERR_NO_MEM);
    fake.create_fails = false;
    CHECK(show_note("A") == ESP_GSP_OK);
    tick();
    CHECK(strcmp(fake.note, "A") == 0);
    finish();
}

/** A timer that cannot be deleted is kept and deleted later; destroy keeps the handle too. */
static void test_timer_delete_failure(void)
{
    start();
    CHECK(show_note("A") == ESP_GSP_OK);
    tick();
    CHECK(show_silence() == ESP_GSP_OK);
    tick();
    fake.delete_fails = true;
    CHECK(show_silence() == ESP_GSP_ERR_TIMEOUT);
    CHECK(app_tuner_last_error(tuner) == ESP_GSP_ERR_TIMEOUT && fake.tick != NULL);
    CHECK(app_tuner_destroy(&tuner) == ESP_GSP_ERR_TIMEOUT && tuner != NULL);
    fake.delete_fails = false;
    CHECK(show_silence() == ESP_GSP_OK);
    CHECK(fake.tick == NULL);
    finish();
}

/** A setter that fails during create makes create fail and leaves no controller and no timer. */
static void test_create_failure(void)
{
    memset(&fake, 0, sizeof fake);
    fake.fails[HINT_TEXT] = true;
    app_tuner_handle_t handle = (app_tuner_handle_t)&fake;
    CHECK(app_tuner_create((esp_gsp_handle_t)&fake, &handle) == ESP_GSP_ERR_TIMEOUT);
    CHECK(handle == NULL && fake.created == 0);
}

static void test_bad_arguments(void)
{
    start();
    app_tuner_handle_t handle = NULL;
    const tuner_view_t view = {.octave = -1};
    CHECK(app_tuner_create((esp_gsp_handle_t)&fake, NULL) == ESP_GSP_ERR_INVALID_ARG);
    CHECK(app_tuner_create(NULL, &handle) == ESP_GSP_ERR_INVALID_ARG && handle == NULL);
    CHECK(app_tuner_show(NULL, &view) == ESP_GSP_ERR_INVALID_ARG);
    CHECK(app_tuner_show(tuner, NULL) == ESP_GSP_ERR_INVALID_ARG);
    CHECK(app_tuner_destroy(NULL) == ESP_GSP_ERR_INVALID_ARG);
    CHECK(app_tuner_destroy(&handle) == ESP_GSP_OK);
    finish();
}

int main(void)
{
    test_silence_has_no_timer();
    test_timer_lives_with_the_note();
    test_failed_value_is_sent_again();
    test_failed_color_is_sent_again();
    test_every_failed_value_is_sent_again();
    test_retry_keeps_the_newer_view();
    test_failed_draw_after_timer_delete();
    test_partial_color_is_not_cached_as_old();
    test_timer_create_failure();
    test_timer_delete_failure();
    test_create_failure();
    test_bad_arguments();
    puts("test_app_tuner: all passed");
    return 0;
}
