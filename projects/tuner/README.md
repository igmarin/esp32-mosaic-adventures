# ESP-Mosaico tuner

A chromatic tuner for guitar and bass. It listens with the board's microphone, shows the note,
octave and cents, and buzzes once when the note comes in tune (within 3 cents). It reads 27 Hz
to about 1230 Hz. It uses no Wi-Fi or accounts, and it stores no audio or configuration.

[How audio becomes a note on screen](main/README.md#audio-to-screen).

## Run it

Do the [setup](../../README.md#setup) first. The first command below is needed once: it fetches
`managed_components`, which the simulator needs. `system-update` builds and installs.
From the workspace root:

```sh
(cd projects/tuner && . ~/esp/esp-idf/export.sh && idf.py reconfigure)
python3 mosaico.py project sim --project projects/tuner --interactive
python3 mosaico.py iris system-update --project projects/tuner
python3 mosaico.py iris logs --project projects/tuner --timeout 30
```

Only on a blank or unverified board, before the first install:

```sh
python3 mosaico.py recover --project projects/tuner
```

| Command | Use it |
|---|---|
| `recover` | Before the first install on a blank or unverified board |
| `iris system-update` | For a new app, or changed resources or partitions |
| `iris app-update` | For code changes only, with identical partition table and resources |

Read the [board rules](../../AGENTS.md#board) before you install.

### Optional UART or USB Serial/JTAG link

In `projects/tuner`, with ESP-IDF activated:

```sh
idf.py -B build-uart -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.application.defaults;sdkconfig.uart.defaults" build
```

For USB Serial/JTAG, replace `uart` with `usj` in both places. The default transports stay on.
UART uses the UART0 console pins at 115200 baud. Each build folder keeps its own `sdkconfig`,
and changing the defaults does not change an existing one.

## Parts

| Part | Job |
|---|---|
| [`main`](main/README.md) | Startup, audio tasks, vibration motor |
| [`app_pitch`](components/app_pitch/README.md) | Finds the pitch in the audio |
| [`app_tuner`](components/app_tuner/README.md) | Note rules, screen and simulator |
| [`app_display`](components/app_display/README.md) | Display and optional touch |

`main` uses the three components. They do not use each other or `main`. Dependency pins are in
`main/idf_component.yml` and `CMakeLists.txt`. To patch a dependency, use a separate checkout
and `override_path`; never edit `managed_components/`. Storage and portability rules are in
[AGENTS.md](AGENTS.md).

## Microphone check

Measured on the board in December 2026, with the onboard microphone at 30 dB gain,
about 30 cm from the instrument. Each open string was played and also tuned up
from below while the readings were logged.

| Instrument | String | Expected | Result |
|---|---|---|---|
| Bass | E | E1, 41.2 Hz | E1, held for several seconds, 41.3 Hz when in tune |
| Bass | A | A1, 55.0 Hz | A1, followed the pitch while tuning |
| Bass | D | D2, 73.4 Hz | D2, followed the pitch while tuning |
| Bass | G | G2, 98.0 Hz | G2, followed the pitch while tuning |
| Guitar | E | E2, 82.4 Hz | E2, at first for only about 0.5 s per pluck |
| Guitar | A | A2, 110.0 Hz | A2, sometimes A1 (one octave low) |
| Guitar | D | D3, 146.8 Hz | D3, sometimes D2 (one octave low) |
| Guitar | G | G3, 196.0 Hz | G3 |
| Guitar | B | B3, 246.9 Hz | B3 |
| Guitar | E | E4, 329.6 Hz | E4 |

- Analysis of one window takes about 11 ms, 21 ms at most (limit 64 ms). With the note rules
  and handing the view to the screen included (#6), not the drawing, the longest reading while
  bass strings sounded took 19.0 ms.
- No audio was lost in about two hours of logging.
- The quiet room reads RMS 0.004 to 0.010, above the 0.003 level threshold, so the
  clarity threshold rejects most room noise.
- In silence the room also gives short bursts (0.5 to 1.5 s) read at 51 to 59 Hz,
  RMS 0.006 to 0.034, clarity 0.81 to 0.92. They are not a steady mains hum: the
  frequency wanders. Since #9, readings below 70 Hz need RMS 0.012 and clarity 0.90
  (from RMS 0.05 up only the usual 0.8 clarity applies), which on the logs rejected 71 of 72 such
  readings and kept 365 of 381 bass readings. On the board, 15 minutes without playing
  gave no reading below 70 Hz.
- With the readings on the screen (#6), the open bass strings E1, A1, D2 and G2 show the
  right note and octave. They were played quietly (RMS 0.012 to 0.023) and each note
  stayed for only about 0.3 to 0.5 s. On E1 and A1 the rule for low notes rejects much of
  the decay: it kept 9 of 28 readings with clarity 0.80 or more (#10).
- The guitar strings have not been logged with the readings on the screen yet.
- Later, on 2026-12-23, over about 77 s with nothing heard near the board, 29 of 1073 readings
  were accepted as notes. 23 were A1 at 54 to 56 Hz (RMS 0.026 to 0.036, clarity 0.90 to
  0.96), which pass the low-note rule. This used an extra-log build from an unmerged local
  branch.

## Known issues

- [#8](https://github.com/igmarin/esp32-mosaic-adventures/issues/8): some strings read in the
  wrong octave.
- [#10](https://github.com/igmarin/esp32-mosaic-adventures/issues/10): guitar low E and quiet
  bass notes show only briefly.
- [#21](https://github.com/igmarin/esp32-mosaic-adventures/issues/21): short false notes with
  nothing playing. They can also buzz the motor.
- [#7](https://github.com/igmarin/esp32-mosaic-adventures/issues/7): the buzz has happened on
  the board, but its acceptance check is pending.

## Tests

`make -C projects/tuner/tests` runs the C tests, including the screen controller against a fake
GSP: [`tests/c/stubs/esp_gsp.h`](../../tests/c/stubs/esp_gsp.h) and the tuner's setters in
`tests/stubs/`. See [Checks](../../README.md#checks).
