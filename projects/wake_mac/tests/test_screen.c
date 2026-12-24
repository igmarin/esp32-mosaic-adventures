// SPDX-License-Identifier: Apache-2.0
// Unit tests for wake_screen. Run with: make -C projects/wake_mac/tests

#include "check.h"
#include "wake_screen.h"

#include <stdio.h>
#include <string.h>

/** The app does nothing yet, and the screen says so. */
static void test_status_says_nothing_is_sent(void)
{
    CHECK(strcmp(wake_screen_status_text(), "Nothing is sent yet") == 0);
}

int main(void)
{
    test_status_says_nothing_is_sent();
    puts("test_screen: all passed");
    return 0;
}
