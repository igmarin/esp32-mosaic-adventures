# app_tuner

The tuner screen. Two parts, both portable between the device and the desktop simulator:

- `tuner_model` (plain C, no GSP): turns one pitch reading per analysis window into a
  `tuner_view_t`, the note, cents, hint, nearest string and a one-shot vibrate flag.
- The controller (`app_tuner.c`): draws `tuner_view_t` values on the GSP scene in
  `ui/main.json` and owns the GUITAR/BASS tabs.

The public dependency is ESP-GSP. There is no dependency on `app_pitch`, `app_display`
or `main`. `host/` builds the same sources with a scripted reading loop for
`mosaico.py project sim`; it is excluded from the ESP32 build.

```c
tuner_model_t model;
tuner_model_init(&model);
app_tuner_handle_t screen;
if (app_tuner_create(ui, &screen) == ESP_GSP_OK) {
    /* Once per reading, from any task: */
    tuner_view_t view = tuner_model_update(&model, app_tuner_instrument(screen), found, hz);
    app_tuner_show(screen, &view);
}
```

## Contract

- `tuner_model_update()` shows the median of the last three readings. Up to three missed
  updates keep the note; the fourth clears it. A detection with a zero, negative, NaN or
  infinite frequency counts as a miss. Within 3 cents is in tune. `vibrate` is true once
  per arrival in tune, and again only after the note changes or the offset passes
  6 cents; only a full median of three readings can vibrate or re-arm.
- `app_tuner_show()` keeps only the latest view and draws it on the next 25 ms timer
  tick, sending only values that changed. It ignores `vibrate`.
- `app_tuner_last_error()` returns the most recent failed GSP call, for diagnostics.
- Text labels never receive an empty string: silence sends a space, because GSP can draw
  an empty string as the missing glyph "?".

## Ownership and lifecycle

`tuner_model_t` is a plain value owned by the caller; it allocates nothing.
`app_tuner_create()` allocates the controller, draws silence on GUITAR, then registers
the scene's one application event callback and one GSP timer. The controller borrows
`ui`, which must outlive it. On the device it lives until reboot. To tear it down, stop
GSP event and timer dispatch first, then call `app_tuner_destroy()`, then close the UI.
A failed destroy keeps the handle so the call can be retried.

## Threading

- GSP setters may be called from any task; GSP queues them and applies them on the
  render task before the next frame (`esp_gsp.h`, "State updates" and "Component API").
- `app_tuner_create()` draws the first frame from the calling task before it registers
  the callback and timer. After that the controller calls setters only on the render
  task, from the tab callback and the timer, and its cache of what is on screen is used
  only there.
- `app_tuner_show()` and `app_tuner_instrument()` touch only atomics, so any task may
  call them (not an ISR). On the device that will be `audio_task`; the readings do not
  reach the screen yet.
- Create, destroy and the GSP callbacks must not run concurrently with each other, and
  destroy must not run concurrently with show or instrument.
- A `tuner_model_t` is not thread safe; update it from one task.
