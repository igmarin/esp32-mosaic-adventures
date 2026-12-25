# app_wake

The Wake the Mac status screen.

| Item | Shows |
|---|---|
| Connection | "Not paired", "Pairing", "Connected" or "Disconnected" |
| Presence | "Present", "Away" or "No sensor" |
| Last wake key | Time passed, in minutes, hours or days (up to 99), or "No wake key sent yet" |
| Pause button | "Pause" or "Resume". While paused, a line says no key is sent |
| Pair button | Only while not paired or disconnected |

## Dimming while away

While "Away", the screen turns black, every text turns dim gray (`#808080`, 5.3:1 on black) and
the buttons keep a faint outline. They still work. The panel brightness does not change.
"No sensor" is never dimmed, or the screen could stay dim for good.

This assumes an AMOLED panel, where black pixels emit no light. The CO5300 is an AMOLED driver,
but the repository does not say what the panel is. How dark the away screen is in a room has not
been checked on the board.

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

The headers in `include/` have the full contracts. Watch for these:

- Call `app_wake_start()` once, from the task that started GSP. It takes one GSP timer and the
  application event callback, and lives until reboot.
- There is no clock. After a wake, call `app_wake_show()` at least once a minute.
- The pause state is not stored, so a restart resumes.
- `on_pair` runs on the GSP render task and must not block.
- A full redraw queues over 20 GSP commands, so `sdkconfig.application.defaults` sets
  `CONFIG_ESP_GSP_QUEUE_DEPTH` to 64 (default 24). Changing defaults does not change an existing
  `build/sdkconfig`: delete it once.
- A character missing from a label's `font_charset` is not drawn correctly (it can show as "?").
  Add it in `ui/main.json` when a text changes.

## Parts

`wake_screen.c` picks texts and colors (tests check a contrast of at least 4.5:1), `app_wake.c`
draws them, and `ui/main.json` is the scene, with fonts and their license in `ui/fonts/`.
`host/` is the simulator, which steps through scripted states.

`../../tests/` runs `app_wake.c` against a fake GSP, buttons included. `tests/test_wake_scene.py`
at the repository root checks the scene: each `font_charset` against the texts in `wake_screen.c`,
and the pause positions, background and pressed color against `wake_screen.h`. Neither proves the
buttons or glyphs on the board.
