// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * Pure screen logic of Wake the Mac: the texts and colors the screen shows for a status.
 *
 * Plain C with no GSP dependency, so it builds and is tested on a computer. The state types are
 * the screen's own: it knows nothing about the sensor or the Bluetooth keyboard. A status is
 * packed into one 32-bit word so the controller can pass it between tasks through a single
 * atomic. Every function is pure and may be called from any task.
 *
 * The texts must stay inside the `font_charset` of their label in `ui/main.json`: a character
 * missing from it is not drawn correctly (it can show as "?").
 */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Bluetooth connection to the Mac. */
typedef enum {
    WAKE_LINK_NOT_PAIRED,   /**< No Mac is paired. */
    WAKE_LINK_PAIRING,      /**< Waiting for a Mac to pair. */
    WAKE_LINK_CONNECTED,    /**< The paired Mac is connected. */
    WAKE_LINK_DISCONNECTED, /**< Paired, but the Mac is not connected. */
} wake_link_t;

/** Whether someone is at the desk. */
typedef enum {
    WAKE_PRESENCE_NO_SENSOR, /**< The motion sensor is not there or cannot be read. */
    WAKE_PRESENCE_AWAY,      /**< Nobody moved for the away time: the screen is dimmed. */
    WAKE_PRESENCE_PRESENT,   /**< Someone moved recently. */
} wake_presence_t;

/** What the application knows. Plain value; all zeros means not paired, no sensor, never woken. */
typedef struct {
    wake_link_t link;         /**< Connection to the Mac. */
    wake_presence_t presence; /**< Whether someone is at the desk. */
    bool has_woken;           /**< false until the first wake key since the start. */
    uint32_t since_wake_s;    /**< Seconds since the last wake key; ignored unless `has_woken`. */
} wake_status_t;

/*
 * Colors as 0xRRGGBB. Every text color is at least 4.5:1 against the color behind it.
 */
/** Screen background while someone is there, or with no sensor. */
#define WAKE_SCREEN_COLOR_BG 0x0E1116
/** Title, "Present", "Not paired". */
#define WAKE_SCREEN_COLOR_TEXT 0xF2F4F7
/** Time since the last wake and the button labels. */
#define WAKE_SCREEN_COLOR_MUTED 0xA0A8B4
/** "Connected". */
#define WAKE_SCREEN_COLOR_GOOD 0x2FD16B
/** "Pairing", "No sensor" and the paused notice. */
#define WAKE_SCREEN_COLOR_WARN 0xFFD23F
/** "Disconnected". */
#define WAKE_SCREEN_COLOR_BAD 0xFF5C5C
/** Button background while not dimmed. */
#define WAKE_SCREEN_COLOR_BUTTON 0x2C333D
/** Button background while pressed; `pressed_color` of the buttons in `ui/main.json`. */
#define WAKE_SCREEN_COLOR_PRESSED 0x000000
/** Screen and button background while away: on an AMOLED panel, as assumed here, black emits no light. */
#define WAKE_SCREEN_COLOR_AWAY_BG 0x000000
/** Every text while away. */
#define WAKE_SCREEN_COLOR_AWAY_TEXT 0x808080

/** x in px of the pause button when the pair button is beside it. */
#define WAKE_SCREEN_PAUSE_X_LEFT 40
/** x in px of the pause button when it is alone: centered on the 480 px screen. */
#define WAKE_SCREEN_PAUSE_X_CENTER 145

/** Ready-to-draw contents of the screen. Texts are never NULL or empty: nothing is a space. */
typedef struct {
    const char *title_text;     /**< Name of the app; static. */
    const char *link_text;      /**< Connection; static. */
    const char *presence_text;  /**< "Present", "Away" or "No sensor"; static. */
    const char *notice_text;    /**< Says that nothing is sent while paused, else " "; static. */
    const char *pause_text;     /**< Label of the pause button: "Pause" or "Resume"; static. */
    const char *pair_text;      /**< Label of the pair button; static. */
    char wake_text[32];         /**< Time since the last wake key. */
    bool pair_visible;          /**< true when pairing can be started: not paired or disconnected. */
    int pause_x;                /**< x in px of the pause button and its label. */
    uint32_t background;        /**< 0xRRGGBB of the screen. */
    uint32_t title_color;       /**< 0xRRGGBB of the title. */
    uint32_t link_color;        /**< 0xRRGGBB of the connection. */
    uint32_t presence_color;    /**< 0xRRGGBB of the presence. */
    uint32_t notice_color;      /**< 0xRRGGBB of the paused notice. */
    uint32_t wake_color;        /**< 0xRRGGBB of the time since the last wake. */
    uint32_t button_color;      /**< 0xRRGGBB behind the button labels. */
    uint32_t button_text_color; /**< 0xRRGGBB of the button labels. */
} wake_screen_t;

/**
 * Pack a status into one word for a lock-free mailbox.
 *
 * The time since the last wake is kept in whole minutes, up to 99 days.
 *
 * @param status Status to pack; must not be NULL. An unknown `link` reads as
 *               WAKE_LINK_DISCONNECTED and an unknown `presence` as WAKE_PRESENCE_NO_SENSOR.
 * @return The packed status; 0 for a status of all zeros.
 */
uint32_t wake_screen_pack(const wake_status_t *status);

/**
 * Decide what the screen shows.
 *
 * While away the screen is dimmed: black background and one dim color for every text. It is
 * never dimmed with no sensor, which would leave it dark for good.
 *
 * @param packed Word from wake_screen_pack().
 * @param paused Whether the owner paused the app.
 * @return Screen contents.
 */
wake_screen_t wake_screen_unpack(uint32_t packed, bool paused);

#ifdef __cplusplus
}
#endif
