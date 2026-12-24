// SPDX-License-Identifier: Apache-2.0
#include "wake_screen.h"

#include <stdio.h>

/* Packed status. All zeros is not paired, no sensor, never woken. */
#define PACK_LINK_SHIFT 0     /* 2 bits: wake_link_t. */
#define PACK_PRESENCE_SHIFT 2 /* 2 bits: wake_presence_t. */
#define PACK_WOKEN_SHIFT 4    /* 1 bit: has_woken. */
#define PACK_MINUTES_SHIFT 5  /* 18 bits: whole minutes since the last wake. */
#define PACK_MINUTES_MASK 0x3FFFFu

/** Longest time since the last wake that is told apart, in minutes: 99 days. */
#define MAX_MINUTES (99u * 24u * 60u)

uint32_t wake_screen_pack(const wake_status_t *status)
{
    const wake_link_t link = (unsigned)status->link > WAKE_LINK_DISCONNECTED ? WAKE_LINK_DISCONNECTED : status->link;
    const wake_presence_t presence =
        (unsigned)status->presence > WAKE_PRESENCE_PRESENT ? WAKE_PRESENCE_NO_SENSOR : status->presence;
    uint32_t minutes = status->has_woken ? status->since_wake_s / 60u : 0u;
    if (minutes > MAX_MINUTES) {
        minutes = MAX_MINUTES;
    }
    return (uint32_t)link << PACK_LINK_SHIFT | (uint32_t)presence << PACK_PRESENCE_SHIFT |
           (uint32_t)status->has_woken << PACK_WOKEN_SHIFT | minutes << PACK_MINUTES_SHIFT;
}

/** Write the time since the last wake, `minutes` ago, into `text` of `size` bytes. */
static void format_wake(char *text, size_t size, uint32_t minutes)
{
    if (minutes == 0) {
        snprintf(text, size, "Last wake: under 1 min ago");
    } else if (minutes < 60u) {
        snprintf(text, size, "Last wake: %u min ago", (unsigned)minutes);
    } else if (minutes < 48u * 60u) {
        snprintf(text, size, "Last wake: %u h %u min ago", (unsigned)(minutes / 60u), (unsigned)(minutes % 60u));
    } else {
        snprintf(text, size, "Last wake: %u days ago", (unsigned)(minutes / (24u * 60u)));
    }
}

wake_screen_t wake_screen_unpack(uint32_t packed, bool paused)
{
    static const char *const LINK_TEXT[] = {"Not paired", "Pairing", "Connected", "Disconnected"};
    static const uint32_t LINK_COLOR[] = {WAKE_SCREEN_COLOR_TEXT, WAKE_SCREEN_COLOR_WARN, WAKE_SCREEN_COLOR_GOOD,
                                          WAKE_SCREEN_COLOR_BAD};
    /* The fourth value of the 2 bits is never packed. */
    static const char *const PRESENCE_TEXT[] = {"No sensor", "Away", "Present", "No sensor"};

    const unsigned link = packed >> PACK_LINK_SHIFT & 3u;
    const unsigned presence = packed >> PACK_PRESENCE_SHIFT & 3u;
    const bool pair_visible = link == WAKE_LINK_NOT_PAIRED || link == WAKE_LINK_DISCONNECTED;

    wake_screen_t screen = {
        .title_text = "Wake the Mac",
        .link_text = LINK_TEXT[link],
        .presence_text = PRESENCE_TEXT[presence],
        /* A space, not "": GSP can draw an empty string as the missing glyph "?". */
        .notice_text = paused ? "Paused: no key is sent" : " ",
        .pause_text = paused ? "Resume" : "Pause",
        .pair_text = "Pair",
        .pair_visible = pair_visible,
        .pause_x = pair_visible ? WAKE_SCREEN_PAUSE_X_LEFT : WAKE_SCREEN_PAUSE_X_CENTER,
        .background = WAKE_SCREEN_COLOR_BG,
        .title_color = WAKE_SCREEN_COLOR_TEXT,
        .link_color = LINK_COLOR[link],
        .presence_color = presence == WAKE_PRESENCE_PRESENT ? WAKE_SCREEN_COLOR_TEXT : WAKE_SCREEN_COLOR_WARN,
        .notice_color = WAKE_SCREEN_COLOR_WARN,
        .wake_color = WAKE_SCREEN_COLOR_MUTED,
        .button_color = WAKE_SCREEN_COLOR_BUTTON,
        .button_text_color = WAKE_SCREEN_COLOR_MUTED,
    };
    if (presence == WAKE_PRESENCE_AWAY) {
        screen.background = WAKE_SCREEN_COLOR_AWAY_BG;
        screen.button_color = WAKE_SCREEN_COLOR_AWAY_BG;
        screen.title_color = screen.link_color = screen.presence_color = screen.notice_color = screen.wake_color =
            screen.button_text_color = WAKE_SCREEN_COLOR_AWAY_TEXT;
    }
    if (packed >> PACK_WOKEN_SHIFT & 1u) {
        format_wake(screen.wake_text, sizeof screen.wake_text, packed >> PACK_MINUTES_SHIFT & PACK_MINUTES_MASK);
    } else {
        snprintf(screen.wake_text, sizeof screen.wake_text, "No wake key sent yet");
    }
    return screen;
}
