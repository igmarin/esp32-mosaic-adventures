# app_tuner

The tuner screen. The same code runs on the board and in the simulator.

| Part | Job |
|---|---|
| `tuner_model` (plain C) | Pitch reading to note, octave, cents, hint and vibrate flag |
| `tuner_screen` (plain C) | That view to label texts, marker position, color and label positions |
| `app_tuner.c` | Sends the result to the scene in `ui/main.json` |
| `host/` | Simulator with scripted readings; not in the ESP32 build |

## What the screen shows

- The note in large type with its octave beside it, like A₂ or E₁ (A4 = 440 Hz, each octave
  starts at C). Any note is shown; there is no instrument choice. The octave tells the low E
  (E2), the high E (E4) and the bass E (E1) apart.
- The cents, a -50 to +50 marker and a hint.
- A fixed help line: `Guitar E2 A2 D3 G3 B3 E4 · Bass E1 A1 D2 G2`.

| Cents off, either way | Color of note, octave and hint |
|---|---|
| 0 to 3 | Green (in tune) |
| 4 to 25 | Yellow |
| 26 to 50 | Red |

## Note rules

- The note shown is the median of the last three readings.
- Up to three missed readings keep the note; the fourth clears it.
- It vibrates once on coming in tune, and again only after the note changes or the offset passes
  6 cents. This needs three readings.

## Use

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

The headers in `include/` have the full contracts. The main points:

- Call `app_tuner_show()` for every reading, from one task at a time, not from an ISR. It calls
  no setter: it stores the latest view and may create or delete the draw timer. That 25 ms timer
  draws the changes on the GSP render task.
- The timer exists only while there is something to draw. If the calls stop, it keeps running,
  so send silence for a while before you stop.
- A failed setter is retried. `app_tuner_last_error()` reports it.
- In silence the note, octave and cents get a space, never an empty string, because GSP can draw
  that as "?". The hint reads "Play a string".
- `ui` must outlive the controller. To tear down: stop GSP timer dispatch, call
  `app_tuner_destroy()`, then close the UI. Do not run create, destroy and show at once.
- Use each `tuner_model_t` from one task.

## Label positions

The note and octave are placed from the ink widths of DejaVu Sans Bold, in tables in
`tuner_screen.c`, so the pair stays centered. `tests/test_tuner_scene.py` at the repository root
fails when the tables do not match the font, and prints the rows to paste. It also checks the
label colors in `ui/main.json` for 4.5:1 contrast, that each `font_charset` holds every character
the code sends, and that the drawn scale matches the marker positions.
`projects/tuner/tests/test_screen.c` checks the colors set at run time.
