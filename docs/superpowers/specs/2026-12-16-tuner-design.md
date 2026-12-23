# Tuner design

Status: approved on 2026-12-16.

## Intent

A desk tuner for guitar and bass that runs on the ESP-Mosaico. It listens all the time, recognizes the note and shows whether to tune the string up or down. It is also the first app in this repository, so it exercises the microphone, display, touch and vibration after the board's recovery.

## Goals

- Work for both guitar and bass through the built-in microphone.
- Recognize any note from B0 (30.9 Hz, the low string of a 5-string bass) up to about 1 kHz.
- Measure within 3 cents of a reference tuner on every open string.

## Non-goals for this version

- Choosing alternate tunings, changing the A4 reference, playing reference tones.
- Wi-Fi, accounts, or storing audio.

## Anti-goals

- Showing a confident reading when there is no clear note.
- Showing the wrong octave on low bass strings.

## Screen

```
┌─────────────────────────────────────────────┐
│                                             │
│                      A₂                     │
│                  -12 cents                  │
│           ──────●─────┃───────────          │
│                   TUNE UP                   │
│                                             │
│ Guitar E2 A2 D3 G3 B3 E4 · Bass E1 A1 D2 G2 │
└─────────────────────────────────────────────┘
```

- The tuner is chromatic and has no instrument choice (issue #4 replaced the GUITAR/BASS tabs and the string row).
- The note shows its octave in smaller type beside it, in scientific pitch notation (A4 = 440 Hz, each octave starts at C): E2 and E4 are the guitar's low and high E, E1 the bass's low E. An octave error is visible instead of hidden.
- A fixed help line near the bottom lists the standard tunings: `Guitar E2 A2 D3 G3 B3 E4 · Bass E1 A1 D2 G2`.
- The marker shows the offset from the nearest note, from -50 to +50 cents.
- The hint reads TUNE UP when flat, TUNE DOWN when sharp and IN TUNE within ±3 cents.
- The note, its octave and the hint are colored by distance, matching the scale's quarters: green within ±3 cents, yellow from 4 to 25 cents either way, red from 26 to 50 cents either way. The words still say which way to turn, so color is never the only cue. The marker stays white. The note and octave are centered as a pair, with the same gap for every note.
- In tune vibrates once. It vibrates again only after the note leaves the in-tune range or changes.
- With no clear note, the screen shows "Play a string".
- Interface text is in English; notes use letter names with the octave (E2 A2 D3).

## Detection

1. Read the microphone at 48 kHz, keep one channel, low-pass and decimate to 8 kHz.
2. Analyze a 256 ms window (2048 samples).
3. First pass: McLeod pitch method over the full range to find the note.
4. Second pass: low-pass the window at five times that frequency, at most 2000 Hz, and measure again within ±10 %.
5. Convert to note and cents with A4 = 440 Hz.

The second pass exists because the upper harmonics of real strings run sharp and bias a single pass. With simulated strings, whose low end was cut to imitate a small microphone, 132 of 132 notes were right with both methods. Median error was 1 to 12 cents with one pass and 0.1 to 1.6 cents with two.

Samples taken while the motor vibrates are discarded, because the microphone would pick it up.

## Constraints

- The real microphone's low-frequency response was the main risk. It was checked on the board in December 2026: the bass low E (41 Hz) is detected. See "Microphone check" in the [tuner README](../../../projects/tuner/README.md).
- An unplugged electric instrument is quiet. The board has to be close to it or to an amplifier.
- The battery is small (65 mAh), so the tuner is meant to be used plugged in.

## Approaches

| Approach | Trade-off |
|---|---|
| **Espressif's app template, with its ESP-GSP display library (chosen)** | Includes a Mac simulator, USB installation and screenshots. The library is less known. |
| LVGL through the board support package | Widely known, but the simulator and installation would have to be set up separately. |

The template's C sources are marked Apache-2.0; keep those notices. Some of its configuration files have no license header, so write our own where practical.

## Testing

1. Automated tests on the Mac with simulated strings, including a weak fundamental and noise.
2. The screen in the simulator: every state, and the low and high E strings of guitar and bass (E1, E2, E4).
3. On the board: every open guitar and bass string against a tuner the user already trusts.

## Left to the builder

Colors, fonts, exact positions, smoothing between readings, and the loudness and clarity thresholds, which are set with real recordings from the board.
