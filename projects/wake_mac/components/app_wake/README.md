# app_wake

The Wake the Mac status screen. It shows:

- The connection to the Mac: "Not paired", "Pairing", "Connected" or "Disconnected".
- Whether someone is at the desk: "Present", "Away" or "No sensor".
- The time since the last wake key, or "No wake key sent yet". There is no clock: the caller
  gives the seconds that passed, and they are shown in minutes, hours or days, up to 99 days.
- A pause button ("Pause" or "Resume"), with a line that says no key is sent while paused.
- A pair button, only while not paired or disconnected.

## Dimming while away

While the presence is "Away" the whole screen turns black, every text turns to one dim gray
(`#808080`, 5.3:1 on black) and the buttons keep only a faint outline. The buttons still work.
The panel's brightness setting is not changed. "No sensor" is never dimmed: without a sensor
the screen would stay dim for good.

This assumes an AMOLED panel, where a black pixel emits no light: the CO5300 is an AMOLED
driver, but the repository does not say what the panel is, and how dark the away screen is in a
room has not been checked on the board.

## Parts

- `wake_screen.c`: plain C texts, colors and layout choices for a status, tested in
  `../../tests/`, which also checks that every text has a contrast of at least 4.5:1.
- `app_wake.c`: draws them with the bindings generated from `ui/main.json`, and handles the
  two buttons.
- `ui/main.json`: the scene, with its fonts and their license in `ui/fonts/`. CMake generates
  the bundle; generated bindings stay in the build.
- `host/`: desktop adapter and its separate CMake build, excluded from the ESP32 build. It
  steps through scripted states every 1.5 s, prints `wake_mac_backend: last_error=...` every
  third step and `wake_mac_backend: pair tapped` for the pair button.

The only public dependency is ESP-GSP. It never imports display, BSP, the sensor, the keyboard
or `main`; the state types in `wake_screen.h` are its own.

## Use

```c
esp_gsp_err_t err = app_wake_start(ui, on_pair, ctx); /* on_pair may be NULL */

const wake_status_t status = {
    .link = WAKE_LINK_CONNECTED,
    .presence = WAKE_PRESENCE_PRESENT,
    .has_woken = true,
    .since_wake_s = 300,
};
app_wake_show(&status);

if (!app_wake_paused()) {
    /* a key may be sent */
}
```

- Call `app_wake_start()` once, from the task that started GSP (Host: before polling). It draws
  the status of all zeros, claims one GSP timer and the application event callback, and lives
  until reboot.
- `app_wake_show()` and `app_wake_paused()` may be called from any task. A status is drawn
  within 100 ms. The screen does not count time: after a wake, call `app_wake_show()` at least
  once a minute.
- The screen owns the pause state. It is not stored, so a restart resumes.
- `on_pair` runs on the GSP render task and must not block.
- A full redraw queues over 20 GSP commands, so the app's `sdkconfig.application.defaults` sets
  `CONFIG_ESP_GSP_QUEUE_DEPTH` to 64 (the default is 24). Changing the defaults does not change
  an existing `build/sdkconfig`: delete it once.
- A character that is not in a label's `font_charset` is not drawn: add it in `ui/main.json`
  when a text changes.
