// SPDX-License-Identifier: Apache-2.0
#pragma once

/**
 * @file
 * Texts of the Wake the Mac screen. Plain C: it builds and is tested on a computer.
 */

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Status line shown under the title.
 *
 * Its characters must be in the `font_charset` of the `status` label in `ui/main.json`, or they
 * are not drawn.
 *
 * @return A static NUL-terminated string, never NULL. The caller must not free it.
 */
const char *wake_screen_status_text(void);

#ifdef __cplusplus
}
#endif
