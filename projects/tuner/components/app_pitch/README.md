# app_pitch

Plain C pitch detection: decimates the microphone's 48 kHz stereo to 8 kHz mono and
finds the fundamental of a 2048-sample window (256 ms). It uses only the C standard
library and `libm`, so it has no ESP-IDF dependency and the unit tests in
`projects/tuner/tests` build it on a development machine. No other component depends
on it except `main`.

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

## Contract

- `app_pitch_decimate()` keeps the low-pass filter history between calls, so a continuous
  stream can be fed in blocks of any multiple of 6 frames with exactly the same result.
  Only the left channel is used.
- `app_pitch_detect()` returns true only for one clear note above the level threshold
  (RMS 0.003, full scale 1) and clarity threshold (0.8). It reports 27 Hz to about
  1230 Hz. A pure tone above that range, up to the 3 kHz cutoff of the decimation
  filter, is rejected rather than reported at a lower octave. A note from about 880 Hz up whose second harmonic is louder than
  its fundamental may also be rejected: a miss is preferred to a wrong octave. A window
  holding a NaN or infinite sample is rejected and its levels read 0.
- Below 70 Hz (first-pass frequency) a reading also needs RMS 0.012 and clarity 0.90;
  from RMS 0.05 up the clarity is not required. Guitar notes start at 82 Hz, so only bass
  E1 and A1 are affected. Measured on the board in December 2026, the quiet room gave
  short bursts read at 51-59 Hz (RMS 0.006-0.034, clarity 0.81-0.92); on those logs the
  gate kept 1 of 72 junk readings and 365 of 381 real bass readings. The trade-off: quiet
  bass decay tails below 70 Hz end a little sooner. A steady hum that passes these
  thresholds is a clear pitch and is reported.
- Accuracy in the unit tests: within 3 cents for synthetic plucks of every string at
  20 dB SNR, and within 3 cents for pure tones from 1000 Hz to the top of the range.
- `app_pitch_levels()` reports the RMS and first-pass clarity of the last window given
  to `app_pitch_detect()`, also when it returned false; both are 0 before the first call.
- Every pointer argument must be non-NULL, except that `app_pitch_destroy(NULL)` does
  nothing.
- `private_include/app_pitch_peak.h` declares the peak interpolation only so
  `tests/test_peak.c` can drive it with exact correlation values; it is not part of the API.
  Its offset is always finite and within half a sample, and its height never exceeds 1.25.

## Window assembler

`window_assembler.h` turns a byte stream of capture blocks into the sliding window
that `app_pitch_detect()` analyzes:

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

- A `window_block_t` is a `gap` count and a `muted` count followed by 384 stereo frames
  (8 ms). Its bytes may arrive in chunks of any size; an incomplete block is never used.
- 8 blocks make one reading (64 ms), which slides the window by 512 samples. From the
  start the first window is ready after 4 readings, then one after each reading.
- A block with a non-zero `gap` (blocks lost, or left out on purpose, before it) restarts
  the window: the reading in progress is dropped, the next reading only warms up the
  decimator filter, and 4 more readings fill the window. `step.gap` reports the count, and
  `step.muted` how many of those were left out on purpose.
- A returned window is valid until the next commit.

## Motor mute

`motor_mute.h` says which capture blocks to leave out because the vibration motor was
audible in them. The caller keeps a deadline in microseconds of a monotonic clock:

```c
until = motor_mute_after_on(now);                  /* just before the motor starts */
/* ... the motor runs ... */
until = motor_mute_after_off(now);                 /* just after it stops */
if (motor_mute_drops(until, now)) { }              /* right after each block is read */
```

A block is dropped when its read ends before the deadline: the 80 ms pulse, then a tail of
120 ms for spin-down (estimated) and 38 ms for audio still queued before the read. A
deadline of 0 drops nothing. The functions keep no state.

## Ownership and lifecycle

`app_pitch_create()` allocates all scratch memory (about 10 KB) once; detection never
allocates. The caller owns the instance and releases it with `app_pitch_destroy()`.
Input and output buffers belong to the caller and are not kept after a call returns.
The caller also owns the `window_assembler_t` memory; it keeps the detector pointer, so
the detector must outlive it, and nothing needs to be released.

## Threading

An instance is not thread safe. Use each instance from one task; on the device that is
`audio_task` in `main`. Separate instances share nothing and may run in parallel.
One analysis takes about 11 ms on the board (21 ms at most, measured December 2026),
well under the 64 ms between readings.
