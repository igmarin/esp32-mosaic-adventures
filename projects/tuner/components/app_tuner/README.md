# app_tuner

The chromatic tuner screen. Three parts, all portable between the device and the desktop
simulator:

- `tuner_model` (plain C, no GSP): turns one pitch reading per analysis window into a
  `tuner_view_t`: the note, its octave, cents, hint and a one-shot vibrate flag. There is no
  instrument: any note is shown, and the octave tells the low E (E2), the high E (E4) and the
  bass E (E1) apart.
- `tuner_screen` (plain C, no GSP): the screen's pure logic. Packs a view into one word for
  the mailbox and unpacks it into the label texts ("A", "2", "-12 cents", "TUNE UP"), the
  marker position, the color and the x of the note and octave labels. Unit-tested in `projects/tuner/tests`.
- The controller (`app_tuner.c`): GSP glue only. It sends what `tuner_screen` decided to the
  scene in `ui/main.json`.

The screen shows the note in large type with its octave in smaller type beside it, like
A₂ or E₁ (scientific pitch notation: A4 = 440 Hz, each octave starts at C). Below are the
cents, the -50..+50 marker, the hint and a fixed help line with the standard tunings,
`Guitar E2 A2 D3 G3 B3 E4 · Bass E1 A1 D2 G2`.

The note, octave and hint are green within ±3 cents, yellow from 4 to 25 cents and red from
26 to 50 cents, either way; the marker stays white. The note and octave are left-aligned
labels whose x is computed from the ink extents of DejaVu Sans Bold (tables in
`tuner_screen.c`), so the pair is centered with an 8 px gap for every note.
`tests/test_tuner_scene.py`, at the repository root, reads those extents from the font named in
`ui/main.json` and fails when the tables no longer match, printing the rows to paste. It also
checks that every label's text color is at least 4.5:1 against the background.

The public dependency is ESP-GSP. There is no dependency on `app_pitch`, `app_display`
or `main`. `host/` builds the same sources with a scripted reading loop for
`mosaico.py project sim`; it is excluded from the ESP32 build.

```c
tuner_model_t model;
tuner_model_init(&model);
app_tuner_handle_t screen;
if (app_tuner_create(ui, &screen) == ESP_GSP_OK) {
    /* Once per reading, from one task at a time: */
    tuner_view_t view = tuner_model_update(&model, found, hz);
    app_tuner_show(screen, &view);
}
```

## Contract

- `tuner_model_update()` shows the median of the last three readings. Up to three missed
  updates keep the note; the fourth clears it. A detection with a zero, negative, NaN or
  infinite frequency counts as a miss. Within 3 cents is in tune. The octave is that of the
  rounded note, so a reading 20 cents flat of C4 shows C, octave 4. `vibrate` is true once
  per arrival in tune, and again only after the note (letter or octave) changes or the
  offset passes 6 cents; only a full median of three readings can vibrate or re-arm.
- `app_tuner_show()` keeps only the latest view and draws it on the next 25 ms timer
  tick, sending only values that changed. A value whose setter fails is sent again every
  tick until it is accepted. It ignores `vibrate`. Cents are clamped to -50..50 and the
  octave to one digit, 0..9.
- The 25 ms timer exists only while there is something to draw. `app_tuner_show()` creates
  it for a new view and deletes it on the first silent call that finds silence already
  drawn, so in silence the controller runs nothing on the render task. A timer that cannot
  be created is retried on the next call. If the calls stop, the timer keeps running and
  nothing is retried, so a caller that stops keeps sending silence for a while first, as
  `main` does when capture has ended.
- `app_tuner_last_error()` returns the most recent failed GSP setter, or failed timer
  creation or deletion in `app_tuner_show()`, for diagnostics.
- Text labels never receive an empty string: silence sends a space, because GSP can draw
  an empty string as the missing glyph "?".

## Ownership and lifecycle

`tuner_model_t` is a plain value owned by the caller; it allocates nothing. `tuner_screen`
has no state. `app_tuner_create()` allocates the controller and draws silence; it holds at
most one GSP timer, and none in silence. It does not use the scene's application event
callback. The controller borrows `ui`, which must outlive it. On the device it lives until
reboot. To tear it down, stop GSP timer dispatch first, then call `app_tuner_destroy()`, then
close the UI. A failed destroy keeps the handle so the call can be retried.

## Threading

- GSP setters may be called from any task; GSP queues them and applies them on the
  render task before the next frame (`esp_gsp.h`, "State updates" and "Component API").
- `app_tuner_create()` draws the first frame from the calling task, before any timer
  exists. After that the controller calls setters only on the render task, from the
  timer, and its cache of what is on screen is used only there.
- `app_tuner_show()` may be called from any task, but from one at a time (not an ISR): it
  owns the timer, and shares only an atomic mailbox with the render task. It calls no
  setter. On the device that is `audio_task`, once per reading.
- Create, destroy and `app_tuner_show()` must not run concurrently with each other.
  Stop GSP timer dispatch before destroy.
- A `tuner_model_t` is not thread safe; update it from one task. `tuner_screen` functions
  are pure and may be called from any task.
