// SPDX-License-Identifier: Apache-2.0
// Unit tests for wake_screen. Run with: make -C projects/wake_mac/tests

#include "check.h"
#include "wake_screen.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/** WCAG 2 minimum contrast for normal text. */
#define MIN_CONTRAST 4.5

static const wake_link_t LINKS[] = {WAKE_LINK_NOT_PAIRED, WAKE_LINK_PAIRING, WAKE_LINK_CONNECTED,
                                    WAKE_LINK_DISCONNECTED};
static const wake_presence_t PRESENCES[] = {WAKE_PRESENCE_NO_SENSOR, WAKE_PRESENCE_AWAY, WAKE_PRESENCE_PRESENT};

/** Screen for a status that never woke the Mac. */
static wake_screen_t screen_for(wake_link_t link, wake_presence_t presence, bool paused)
{
    const wake_status_t status = {.link = link, .presence = presence};
    return wake_screen_unpack(wake_screen_pack(&status), paused);
}

/** WCAG 2 relative luminance of a 0xRRGGBB color as the RGB565 panel shows it, low bits dropped. */
static double luminance(uint32_t rgb)
{
    double channel[3];
    rgb &= 0xF8FCF8;
    for (int i = 0; i < 3; i++) {
        const double value = ((rgb >> (16 - 8 * i)) & 0xFF) / 255.0;
        channel[i] = value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * channel[0] + 0.7152 * channel[1] + 0.0722 * channel[2];
}

/** WCAG 2 contrast ratio of two colors, 1 to 21. */
static double contrast(uint32_t a, uint32_t b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (fmax(la, lb) + 0.05) / (fmin(la, lb) + 0.05);
}

/** Every connection has its own text and color, and pairing is offered only without a Mac. */
static void test_link(void)
{
    static const char *const text[] = {"Not paired", "Pairing", "Connected", "Disconnected"};
    static const uint32_t color[] = {WAKE_SCREEN_COLOR_TEXT, WAKE_SCREEN_COLOR_WARN, WAKE_SCREEN_COLOR_GOOD,
                                     WAKE_SCREEN_COLOR_BAD};
    static const bool pair[] = {true, false, false, true};
    for (int i = 0; i < 4; i++) {
        const wake_screen_t screen = screen_for(LINKS[i], WAKE_PRESENCE_PRESENT, false);
        CHECK(strcmp(screen.link_text, text[i]) == 0);
        CHECK(screen.link_color == color[i]);
        CHECK(screen.pair_visible == pair[i]);
        CHECK(screen.pause_x == (pair[i] ? WAKE_SCREEN_PAUSE_X_LEFT : WAKE_SCREEN_PAUSE_X_CENTER));
    }
}

/** Present, away and no sensor are told apart, and only away dims the screen. */
static void test_presence(void)
{
    wake_screen_t screen = screen_for(WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, false);
    CHECK(strcmp(screen.title_text, "Wake the Mac") == 0);
    CHECK(strcmp(screen.presence_text, "Present") == 0);
    CHECK(screen.background == WAKE_SCREEN_COLOR_BG);
    CHECK(screen.button_color == WAKE_SCREEN_COLOR_BUTTON);
    CHECK(screen.title_color == WAKE_SCREEN_COLOR_TEXT);
    CHECK(screen.presence_color == WAKE_SCREEN_COLOR_TEXT);
    CHECK(screen.notice_color == WAKE_SCREEN_COLOR_WARN);
    CHECK(screen.wake_color == WAKE_SCREEN_COLOR_MUTED);
    CHECK(screen.button_text_color == WAKE_SCREEN_COLOR_MUTED);

    screen = screen_for(WAKE_LINK_CONNECTED, WAKE_PRESENCE_NO_SENSOR, false);
    CHECK(strcmp(screen.presence_text, "No sensor") == 0);
    CHECK(screen.presence_color == WAKE_SCREEN_COLOR_WARN);
    CHECK(screen.background == WAKE_SCREEN_COLOR_BG);

    screen = screen_for(WAKE_LINK_CONNECTED, WAKE_PRESENCE_AWAY, true);
    CHECK(strcmp(screen.presence_text, "Away") == 0);
    CHECK(screen.background == WAKE_SCREEN_COLOR_AWAY_BG);
    CHECK(screen.button_color == WAKE_SCREEN_COLOR_AWAY_BG);
    CHECK(screen.title_color == WAKE_SCREEN_COLOR_AWAY_TEXT);
    CHECK(screen.link_color == WAKE_SCREEN_COLOR_AWAY_TEXT);
    CHECK(screen.presence_color == WAKE_SCREEN_COLOR_AWAY_TEXT);
    CHECK(screen.notice_color == WAKE_SCREEN_COLOR_AWAY_TEXT);
    CHECK(screen.wake_color == WAKE_SCREEN_COLOR_AWAY_TEXT);
    CHECK(screen.button_text_color == WAKE_SCREEN_COLOR_AWAY_TEXT);
}

/** The pause button offers the other state, and the screen says that nothing is sent. */
static void test_pause(void)
{
    wake_screen_t screen = screen_for(WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, false);
    CHECK(strcmp(screen.pause_text, "Pause") == 0);
    CHECK(strcmp(screen.notice_text, " ") == 0);
    CHECK(strcmp(screen.pair_text, "Pair") == 0);

    screen = screen_for(WAKE_LINK_CONNECTED, WAKE_PRESENCE_PRESENT, true);
    CHECK(strcmp(screen.pause_text, "Resume") == 0);
    CHECK(strcmp(screen.notice_text, "Paused: no key is sent") == 0);
}

/** Text of the time since the last wake, `seconds` ago. */
static const char *wake_text(uint32_t seconds)
{
    static wake_screen_t screen;
    const wake_status_t status = {.has_woken = true, .since_wake_s = seconds};
    screen = wake_screen_unpack(wake_screen_pack(&status), false);
    return screen.wake_text;
}

/** The time since the last wake is shown in the largest useful units, and is capped. */
static void test_time_since_wake(void)
{
    const wake_status_t never = {.has_woken = false, .since_wake_s = 3600};
    CHECK(strcmp(wake_screen_unpack(wake_screen_pack(&never), false).wake_text, "No wake key sent yet") == 0);

    CHECK(strcmp(wake_text(0), "Last wake: under 1 min ago") == 0);
    CHECK(strcmp(wake_text(59), "Last wake: under 1 min ago") == 0);
    CHECK(strcmp(wake_text(60), "Last wake: 1 min ago") == 0);
    CHECK(strcmp(wake_text(59 * 60 + 59), "Last wake: 59 min ago") == 0);
    CHECK(strcmp(wake_text(60 * 60), "Last wake: 1 h 0 min ago") == 0);
    CHECK(strcmp(wake_text(47 * 3600 + 59 * 60), "Last wake: 47 h 59 min ago") == 0);
    CHECK(strcmp(wake_text(48 * 3600), "Last wake: 2 days ago") == 0);
    CHECK(strcmp(wake_text(99 * 86400), "Last wake: 99 days ago") == 0);
    CHECK(strcmp(wake_text(UINT32_MAX), "Last wake: 99 days ago") == 0);
}

/** Values outside the enums show as disconnected and no sensor, and never as connected. */
static void test_unknown_values(void)
{
    const wake_status_t status = {.link = (wake_link_t)6, .presence = (wake_presence_t)5};
    const wake_screen_t screen = wake_screen_unpack(wake_screen_pack(&status), false);
    CHECK(strcmp(screen.link_text, "Disconnected") == 0);
    CHECK(strcmp(screen.presence_text, "No sensor") == 0);
}

/** A status of all zeros is the honest start: not paired, no sensor, never woken. */
static void test_start(void)
{
    const wake_status_t status = {0};
    CHECK(wake_screen_pack(&status) == 0);
}

/** Every text, in every state, is readable on the color behind it, also on a pressed button. */
static void test_contrast(void)
{
    CHECK(contrast(0x000000, 0xFFFFFF) > 20.0);
    for (int link = 0; link < 4; link++) {
        for (int presence = 0; presence < 3; presence++) {
            for (int paused = 0; paused < 2; paused++) {
                const wake_screen_t screen = screen_for(LINKS[link], PRESENCES[presence], paused);
                CHECK(contrast(screen.title_color, screen.background) >= MIN_CONTRAST);
                CHECK(contrast(screen.link_color, screen.background) >= MIN_CONTRAST);
                CHECK(contrast(screen.presence_color, screen.background) >= MIN_CONTRAST);
                CHECK(contrast(screen.notice_color, screen.background) >= MIN_CONTRAST);
                CHECK(contrast(screen.wake_color, screen.background) >= MIN_CONTRAST);
                CHECK(contrast(screen.button_text_color, screen.button_color) >= MIN_CONTRAST);
                CHECK(contrast(screen.button_text_color, WAKE_SCREEN_COLOR_PRESSED) >= MIN_CONTRAST);
            }
        }
    }
}

int main(void)
{
    test_link();
    test_presence();
    test_pause();
    test_time_since_wake();
    test_unknown_values();
    test_start();
    test_contrast();
    puts("test_screen: all passed");
    return 0;
}
