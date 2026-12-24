// SPDX-License-Identifier: Apache-2.0
// Unit tests for the app_wake controller against a fake GSP. Run with: make -C projects/wake_mac/tests

#include "app_wake.h"
#include "bundle_gsp.h"
#include "check.h"

#include <stdio.h>
#include <string.h>

/** The setters of the fake scene, in no particular order. */
typedef enum {
    BACKGROUND_COLOR,
    TITLE_TEXT,
    TITLE_COLOR,
    LINK_TEXT,
    LINK_COLOR,
    PRESENCE_TEXT,
    PRESENCE_COLOR,
    NOTICE_TEXT,
    NOTICE_COLOR,
    WAKE_TEXT,
    WAKE_COLOR,
    PAUSE_X,
    PAUSE_COLOR,
    PAUSE_LABEL_X,
    PAUSE_LABEL_TEXT,
    PAUSE_LABEL_COLOR,
    PAIR_VISIBLE,
    PAIR_COLOR,
    PAIR_LABEL_VISIBLE,
    PAIR_LABEL_TEXT,
    PAIR_LABEL_COLOR,
    SETTERS,
} setter_t;

/** Bytes of one value on the fake screen: the longest text the controller sends. */
#define VALUE_SIZE 32

/** Every value of the screen, as text: what each setter last accepted. */
typedef struct {
    char value[SETTERS][VALUE_SIZE];
} values_t;

/** The fake GSP: what was asked of it and what it should answer. */
static struct {
    values_t screen;               /**< Last value each setter accepted; empty before the first. */
    int calls[SETTERS];            /**< Calls of each setter since the last forget(). */
    esp_gsp_err_t errors[SETTERS]; /**< What each setter answers; other than ESP_GSP_OK, nothing is accepted. */
    esp_gsp_timer_cb_t tick;       /**< Callback of the live timer, or NULL. */
    void *tick_ctx;                /**< Context of the live timer. */
    uint32_t period_ms;            /**< Period of the live timer. */
    bool create_fails;             /**< esp_gsp_timer_create() returns NULL. */
    bool delete_fails;             /**< esp_gsp_timer_delete() fails. */
    esp_gsp_event_cb_t on_event;   /**< Registered event callback, or NULL. */
    void *event_ctx;               /**< Context of the event callback. */
    esp_gsp_err_t register_error;  /**< What esp_gsp_on_event() answers. */
    int registrations;             /**< Calls of esp_gsp_on_event(). */
} fake;

static int ui_token;
static int timer_token;
/** The instance given to the controller. */
#define UI ((esp_gsp_handle_t)(&ui_token))

/** Taps the pair callback received. */
static int pairs;

static void on_pair(void *ctx)
{
    CHECK(ctx == &pairs);
    pairs++;
}

static esp_gsp_err_t text_setter(esp_gsp_handle_t gsp, setter_t setter, const char *text)
{
    CHECK(gsp == UI);
    fake.calls[setter]++;
    if (fake.errors[setter] != ESP_GSP_OK) {
        return fake.errors[setter];
    }
    /* Copied: the text may point into the caller's stack. */
    CHECK(strlen(text) < VALUE_SIZE);
    snprintf(fake.screen.value[setter], VALUE_SIZE, "%s", text);
    return ESP_GSP_OK;
}

static esp_gsp_err_t number_setter(esp_gsp_handle_t gsp, setter_t setter, long number)
{
    char text[VALUE_SIZE];
    snprintf(text, sizeof text, "%ld", number);
    return text_setter(gsp, setter, text);
}

esp_gsp_err_t gsp_wake_background_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, BACKGROUND_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_title_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, TITLE_TEXT, text);
}

esp_gsp_err_t gsp_wake_title_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, TITLE_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_link_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, LINK_TEXT, text);
}

esp_gsp_err_t gsp_wake_link_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, LINK_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_presence_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, PRESENCE_TEXT, text);
}

esp_gsp_err_t gsp_wake_presence_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, PRESENCE_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_notice_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, NOTICE_TEXT, text);
}

esp_gsp_err_t gsp_wake_notice_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, NOTICE_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_wake_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, WAKE_TEXT, text);
}

esp_gsp_err_t gsp_wake_wake_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, WAKE_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_pause_set_x(esp_gsp_handle_t gsp, int32_t x)
{
    return number_setter(gsp, PAUSE_X, x);
}

esp_gsp_err_t gsp_wake_pause_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, PAUSE_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_pause_label_set_x(esp_gsp_handle_t gsp, int32_t x)
{
    return number_setter(gsp, PAUSE_LABEL_X, x);
}

esp_gsp_err_t gsp_wake_pause_label_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, PAUSE_LABEL_TEXT, text);
}

esp_gsp_err_t gsp_wake_pause_label_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, PAUSE_LABEL_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_pair_set_visible(esp_gsp_handle_t gsp, bool visible)
{
    return number_setter(gsp, PAIR_VISIBLE, visible);
}

esp_gsp_err_t gsp_wake_pair_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, PAIR_COLOR, (long)rgb888);
}

esp_gsp_err_t gsp_wake_pair_label_set_visible(esp_gsp_handle_t gsp, bool visible)
{
    return number_setter(gsp, PAIR_LABEL_VISIBLE, visible);
}

esp_gsp_err_t gsp_wake_pair_label_set_text(esp_gsp_handle_t gsp, const char *text)
{
    return text_setter(gsp, PAIR_LABEL_TEXT, text);
}

esp_gsp_err_t gsp_wake_pair_label_set_color_rgb888(esp_gsp_handle_t gsp, uint32_t rgb888)
{
    return number_setter(gsp, PAIR_LABEL_COLOR, (long)rgb888);
}

void *esp_gsp_timer_create(esp_gsp_handle_t gsp, uint32_t period_ms, esp_gsp_timer_cb_t cb, void *user_ctx)
{
    CHECK(gsp == UI && fake.tick == NULL);
    if (fake.create_fails) {
        return NULL;
    }
    fake.tick = cb;
    fake.tick_ctx = user_ctx;
    fake.period_ms = period_ms;
    return &timer_token;
}

esp_gsp_err_t esp_gsp_timer_delete(esp_gsp_handle_t gsp, void *timer)
{
    CHECK(gsp == UI && timer == &timer_token && fake.tick != NULL);
    if (fake.delete_fails) {
        return ESP_GSP_ERR_TIMEOUT;
    }
    fake.tick = NULL;
    return ESP_GSP_OK;
}

esp_gsp_err_t esp_gsp_on_event(esp_gsp_handle_t gsp, esp_gsp_event_cb_t cb, void *user_ctx)
{
    CHECK(gsp == UI);
    fake.registrations++;
    if (fake.register_error == ESP_GSP_OK) {
        fake.on_event = cb;
        fake.event_ctx = user_ctx;
    }
    return fake.register_error;
}

/** Fire the timer once, as the render task would. */
static void tick(void)
{
    CHECK(fake.tick != NULL);
    fake.tick(UI, fake.tick_ctx);
}

/** Deliver an event, as the render task would. */
static void deliver(esp_gsp_event_type_t type, uint16_t action_id)
{
    const esp_gsp_event_t event = {.type = type, .action_id = action_id};
    CHECK(fake.on_event != NULL);
    fake.on_event(UI, &event, fake.event_ctx);
}

/** Tap the button with this callback. */
static void tap(uint16_t action_id)
{
    deliver(ESP_GSP_EVENT_CALL, action_id);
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

/** Every setter was called exactly once since the last forget(). */
static bool sent_everything_once(void)
{
    for (int i = 0; i < SETTERS; i++) {
        if (fake.calls[i] != 1) {
            return false;
        }
    }
    return true;
}

static void put(values_t *values, setter_t setter, const char *text)
{
    snprintf(values->value[setter], VALUE_SIZE, "%s", text);
}

static void put_number(values_t *values, setter_t setter, long number)
{
    snprintf(values->value[setter], VALUE_SIZE, "%ld", number);
}

/** The screen wake_screen.h decides for a status, value by value. */
static values_t expected(const wake_status_t *status, bool paused)
{
    const wake_screen_t screen = wake_screen_unpack(wake_screen_pack(status), paused);
    values_t values;
    memset(&values, 0, sizeof values);
    put_number(&values, BACKGROUND_COLOR, (long)screen.background);
    put(&values, TITLE_TEXT, screen.title_text);
    put_number(&values, TITLE_COLOR, (long)screen.title_color);
    put(&values, LINK_TEXT, screen.link_text);
    put_number(&values, LINK_COLOR, (long)screen.link_color);
    put(&values, PRESENCE_TEXT, screen.presence_text);
    put_number(&values, PRESENCE_COLOR, (long)screen.presence_color);
    put(&values, NOTICE_TEXT, screen.notice_text);
    put_number(&values, NOTICE_COLOR, (long)screen.notice_color);
    put(&values, WAKE_TEXT, screen.wake_text);
    put_number(&values, WAKE_COLOR, (long)screen.wake_color);
    put_number(&values, PAUSE_X, screen.pause_x);
    put_number(&values, PAUSE_COLOR, (long)screen.button_color);
    put_number(&values, PAUSE_LABEL_X, screen.pause_x);
    put(&values, PAUSE_LABEL_TEXT, screen.pause_text);
    put_number(&values, PAUSE_LABEL_COLOR, (long)screen.button_text_color);
    put_number(&values, PAIR_VISIBLE, screen.pair_visible);
    put_number(&values, PAIR_COLOR, (long)screen.button_color);
    put_number(&values, PAIR_LABEL_VISIBLE, screen.pair_visible);
    put(&values, PAIR_LABEL_TEXT, screen.pair_text);
    put_number(&values, PAIR_LABEL_COLOR, (long)screen.button_text_color);
    return values;
}

/** Whether every value on the fake screen is the one for this status. */
static bool shows(const wake_status_t *status, bool paused)
{
    const values_t values = expected(status, paused);
    bool same = true;
    for (int i = 0; i < SETTERS; i++) {
        if (strcmp(fake.screen.value[i], values.value[i]) != 0) {
            fprintf(stderr, "setter %d shows \"%s\", not \"%s\"\n", i, fake.screen.value[i], values.value[i]);
            same = false;
        }
    }
    return same;
}

static const wake_status_t ZERO = {0};
static const wake_status_t PRESENT = {WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, true, 5 * 60};
static const wake_status_t AWAY = {WAKE_LINK_DISCONNECTED, WAKE_PRESENCE_AWAY, true, 2 * 3600};
static const wake_status_t PAIRING = {WAKE_LINK_PAIRING, WAKE_PRESENCE_PRESENT, false, 0};

/**
 * A new fake, with the controller's pause off and its status all zeros. The controller is a single
 * static instance, so what one test leaves in it is undone through its own API.
 */
static void reset(void)
{
    if (app_wake_paused()) {
        tap(GSP_ACT_ID_PAUSE_TAP);
    }
    CHECK(!app_wake_paused());
    app_wake_show(&ZERO);
    memset(&fake, 0, sizeof fake);
    pairs = 0;
}

/** A new fake and a controller started on it, with the pair callback. */
static void start(void)
{
    reset();
    CHECK(app_wake_start(UI, on_pair, &pairs) == ESP_GSP_OK);
    CHECK(fake.tick != NULL && fake.on_event != NULL);
    forget();
}

/** Must run first: the controller has not been told a status or tapped yet. */
static void test_first_frame(void)
{
    CHECK(app_wake_start(UI, on_pair, &pairs) == ESP_GSP_OK);
    CHECK(sent_everything_once() && shows(&ZERO, false));
    CHECK(!app_wake_paused());
    CHECK(app_wake_last_error() == ESP_GSP_OK);
    CHECK(fake.tick != NULL && fake.registrations == 1);
    CHECK(fake.period_ms > 0 && fake.period_ms <= 100); /* app_wake.h: drawn within 100 ms. */
    forget();
    tick();
    CHECK(total_calls() == 0);
}

/** A new status is drawn by the next tick, once; an unchanged one and NULL send nothing. */
static void test_status_is_drawn_by_the_timer(void)
{
    start();
    const wake_status_t *const statuses[] = {&PRESENT, &AWAY, &PAIRING, &ZERO};
    for (size_t i = 0; i < sizeof statuses / sizeof statuses[0]; i++) {
        forget();
        app_wake_show(statuses[i]);
        CHECK(total_calls() == 0); /* Drawn by the render task, not by show(). */
        tick();
        CHECK(sent_everything_once() && shows(statuses[i], false));
        forget();
        app_wake_show(statuses[i]);
        app_wake_show(NULL);
        tick();
        CHECK(total_calls() == 0);
    }
}

/** Each tap on pause toggles it, the next tick draws it, and pairing is not started. */
static void test_pause_tap(void)
{
    start();
    const wake_status_t *const statuses[] = {&PRESENT, &AWAY};
    for (size_t i = 0; i < sizeof statuses / sizeof statuses[0]; i++) {
        app_wake_show(statuses[i]);
        tick();
        forget();
        tap(GSP_ACT_ID_PAUSE_TAP);
        CHECK(app_wake_paused() && total_calls() == 0);
        tick();
        CHECK(sent_everything_once() && shows(statuses[i], true));

        forget();
        tap(GSP_ACT_ID_PAUSE_TAP);
        CHECK(!app_wake_paused());
        tick();
        CHECK(sent_everything_once() && shows(statuses[i], false));
    }
    CHECK(pairs == 0);
}

/** A status that changes while paused is drawn as paused. */
static void test_status_while_paused(void)
{
    start();
    tap(GSP_ACT_ID_PAUSE_TAP);
    tick();
    app_wake_show(&PRESENT);
    tick();
    CHECK(app_wake_paused() && shows(&PRESENT, true));
}

/** A tap on pair calls the callback with its context and changes nothing on the screen. */
static void test_pair_tap(void)
{
    start();
    tap(GSP_ACT_ID_PAIR_TAP);
    tap(GSP_ACT_ID_PAIR_TAP);
    CHECK(pairs == 2 && !app_wake_paused());
    tick();
    CHECK(total_calls() == 0);
}

/** Without a callback a tap on pair does nothing. */
static void test_pair_tap_without_callback(void)
{
    reset();
    CHECK(app_wake_start(UI, NULL, NULL) == ESP_GSP_OK);
    forget();
    tap(GSP_ACT_ID_PAIR_TAP);
    tick();
    CHECK(pairs == 0 && !app_wake_paused() && total_calls() == 0);
}

/** Events that are neither button are ignored. */
static void test_other_events(void)
{
    start();
    deliver(ESP_GSP_EVENT_SCENE_CHANGED, GSP_ACT_ID_PAIR_TAP);
    deliver(ESP_GSP_EVENT_SCENE_CHANGED, GSP_ACT_ID_PAUSE_TAP);
    deliver(ESP_GSP_EVENT_CALL, 7);
    CHECK(pairs == 0 && !app_wake_paused());
}

/**
 * Whichever setter fails, the next tick sends everything again, and then nothing. The last error
 * stays after that redraw, until a later one replaces it.
 */
static void test_failed_setter_is_redrawn(void)
{
    for (int failing = 0; failing < SETTERS; failing++) {
        start();
        fake.errors[failing] = ESP_GSP_ERR_TIMEOUT;
        app_wake_show(&PRESENT);
        tick();
        CHECK(app_wake_last_error() == ESP_GSP_ERR_TIMEOUT);
        fake.errors[failing] = ESP_GSP_OK;
        forget();
        tick(); /* No new status is needed. */
        CHECK(sent_everything_once() && shows(&PRESENT, false));
        CHECK(app_wake_last_error() == ESP_GSP_ERR_TIMEOUT);
        forget();
        tick();
        CHECK(total_calls() == 0);

        fake.errors[failing] = ESP_GSP_ERR_NO_MEM;
        app_wake_show(&AWAY);
        tick();
        CHECK(app_wake_last_error() == ESP_GSP_ERR_NO_MEM);
    }
}

/** A half drawn screen is repaired even when the status goes back to the last complete one. */
static void test_failed_draw_then_old_status(void)
{
    start();
    fake.errors[PAIR_LABEL_COLOR] = ESP_GSP_ERR_TIMEOUT;
    app_wake_show(&PRESENT);
    tick();
    fake.errors[PAIR_LABEL_COLOR] = ESP_GSP_OK;
    app_wake_show(&ZERO);
    forget();
    tick();
    CHECK(sent_everything_once() && shows(&ZERO, false));
}

/** Without a GSP instance nothing is called. */
static void test_start_without_ui(void)
{
    reset();
    CHECK(app_wake_start(NULL, on_pair, &pairs) == ESP_GSP_ERR_INVALID_ARG);
    CHECK(total_calls() == 0 && fake.tick == NULL && fake.registrations == 0);
}

/** A first frame that fails is reported, and no timer or events are set up. */
static void test_start_draw_failure(void)
{
    reset();
    fake.errors[TITLE_TEXT] = ESP_GSP_ERR_TIMEOUT;
    CHECK(app_wake_start(UI, on_pair, &pairs) == ESP_GSP_ERR_TIMEOUT);
    CHECK(app_wake_last_error() == ESP_GSP_ERR_TIMEOUT);
    CHECK(fake.tick == NULL && fake.registrations == 0);

    /* A later start forgets the error. */
    start();
    CHECK(app_wake_last_error() == ESP_GSP_OK);
}

/** A timer that cannot be created is reported, and no events are set up. */
static void test_start_timer_failure(void)
{
    reset();
    fake.create_fails = true;
    CHECK(app_wake_start(UI, on_pair, &pairs) == ESP_GSP_ERR_NO_MEM);
    CHECK(fake.registrations == 0);
}

/** A failed event registration is returned and leaves no timer. */
static void test_start_event_failure(void)
{
    reset();
    fake.register_error = ESP_GSP_ERR_NO_MEM;
    CHECK(app_wake_start(UI, on_pair, &pairs) == ESP_GSP_ERR_NO_MEM);
    CHECK(fake.tick == NULL);
    CHECK(app_wake_last_error() == ESP_GSP_OK);
}

/** When the timer of a failed start cannot be deleted, that error is kept for the diagnostics. */
static void test_start_event_and_delete_failure(void)
{
    reset();
    fake.register_error = ESP_GSP_ERR_NO_MEM;
    fake.delete_fails = true;
    CHECK(app_wake_start(UI, on_pair, &pairs) == ESP_GSP_ERR_NO_MEM);
    CHECK(app_wake_last_error() == ESP_GSP_ERR_TIMEOUT);
}

int main(void)
{
    test_first_frame();
    test_status_is_drawn_by_the_timer();
    test_pause_tap();
    test_status_while_paused();
    test_pair_tap();
    test_pair_tap_without_callback();
    test_other_events();
    test_failed_setter_is_redrawn();
    test_failed_draw_then_old_status();
    test_start_without_ui();
    test_start_draw_failure();
    test_start_timer_failure();
    test_start_event_failure();
    test_start_event_and_delete_failure();
    puts("test_app_wake: all passed");
    return 0;
}
