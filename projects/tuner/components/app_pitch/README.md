# app_pitch

Finds the note in the microphone audio. Plain C with `libm`, so it is tested on a computer. Only
`main` uses it.

## Detector

`app_pitch.h` turns 48 kHz stereo into 8 kHz mono (left channel) and finds the pitch of a
2048-sample window (256 ms).

```c
app_pitch_t *pitch = app_pitch_create();           /* NULL when out of memory */
app_pitch_decimate(pitch, stereo, 3072, window + APP_PITCH_WINDOW - 512);
float hz;
if (app_pitch_detect(pitch, window, &hz)) {
    /* hz is 27 to about 1230 */
}
float rms, clarity;
app_pitch_levels(pitch, &rms, &clarity);            /* levels of that window */
app_pitch_destroy(pitch);
```

- A note needs RMS 0.003 (full scale 1) and clarity 0.8.
- Below 70 Hz it needs RMS 0.012 and clarity 0.90 (from RMS 0.05 up only the usual 0.8 clarity
  applies). This blocks most [quiet room noise](../../README.md#microphone-check). Quiet bass
  decays below 70 Hz are cut short.
- A miss is preferred to a wrong octave: a tone above the range (up to 3 kHz) is rejected, and so
  may be a note from about 880 Hz whose second harmonic is louder than the note. Low strings
  [still misread](https://github.com/igmarin/esp32-mosaic-adventures/issues/8).
- A steady hum that passes the thresholds is reported as a note.
- Unit tests: within 3 cents for synthetic plucks of every string at 20 dB SNR, and for pure
  tones from 1000 Hz to the top of the range.
- It allocates about 10 KB once, in `app_pitch_create()`.

## Window assembler

```c
window_assembler_init(assembler, pitch);           /* about 22 KB, not on the stack */
size_t space;
void *into = window_assembler_input(assembler, &space);
size_t got = receive(into, space);                 /* any count up to space */
window_step_t step = window_assembler_commit(assembler, got);
if (step.window != NULL) {
    app_pitch_detect(pitch, step.window, &hz);
}
```

- A block holds a `gap` count, a `muted` count and 8 ms of stereo audio.
- 8 blocks make one reading (64 ms). The first window is ready after 4 readings, then one after
  each reading.
- A block with a `gap` restarts the window: the next reading only warms up the filter, and 4 more
  fill the window. So no window mixes audio from before and after a gap.
- The detector must outlive the assembler.

## Motor mute

`motor_mute.h` also drives the buzz. The caller passes in the motor switch, the stop timer, the
clock and a failure report.

```c
static motor_mute_t motor = {.motor_set = set, .stop_after = arm, .now_us = now, .failed = log_it};
motor_mute_buzz(&motor);                           /* true when a buzz started */
motor_mute_stop(&motor);                           /* from the stop timer */
if (motor_mute_drops(&motor, now())) { }           /* right after each block is read */
```

| Muted for | Time |
|---|---|
| Buzz | 80 ms |
| Motor spin-down | 120 ms (estimate, not measured) |
| Audio still queued in the I2S DMA | 38 ms |

The last two count from the real stop.

## Ownership and threading

The caller owns the detector, the assembler, the motor and all buffers. Use each detector and
assembler from one task. A motor is shared: buzz from one task, stop from the stop timer, and ask
`motor_mute_drops()` from any task.
