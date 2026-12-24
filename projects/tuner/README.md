# ESP-Mosaico tuner

A chromatic guitar and bass tuner, created with `python mosaico.py project init tuner`.
The same GSP scene and portable C UI run on PC and ESP-Mosaico.

From the workspace root:

```sh
python mosaico.py project sim --project projects/tuner --interactive
python mosaico.py recover
python mosaico.py iris system-update --project projects/tuner
```

Run `recover` before the first install on a blank or unverified device.
Use `system-update` for new apps or changed resources/layouts. Use `app-update`
only for code changes with an identical full partition table and resources.

To add an Iris UART link, run from the generated project directory with ESP-IDF
activated:

```sh
idf.py -B build-uart -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;sdkconfig.application.defaults;sdkconfig.uart.defaults" build
```

For USB Serial/JTAG, replace `uart` with `usj` in the build directory and overlay
filename. These optional overlays retain the default transports. UART uses the
UART0 console pins at 115200 baud. Separate build directories keep each generated
`sdkconfig` independent; changing defaults does not override an existing config.

Application components:

- `components/app_tuner`: the chromatic tuner screen: the plain C `tuner_model` that turns
  a frequency into a note, octave and cents, the plain C `tuner_screen` that turns that into
  label texts and the marker position, and the GSP controller (`app_tuner.c`). There is no
  instrument choice; a help line lists the standard guitar and bass tunings.
- `components/app_pitch`: plain C decimation, assembly of the analysis window from
  capture blocks, which blocks to leave out while the motor vibrates, and pitch detection.
- `components/app_display`: BSP-to-GSP display and optional touch policy.
- `main`: device startup, audio tasks, the vibration motor and dependency composition. The
  tuner buzzes once when a note comes in tune (see `main/README.md`).
- `components/app_tuner/host`: desktop adapter and its separate CMake build,
  reusing the same controller and model with scripted readings instead of the
  microphone; excluded from the ESP32 build.
- `components/app_tuner/ui/main.json`: authored scene; generated bindings and bundles stay in the build.

`project sim` discovers a unique scene under `components/*/ui/main.json` (or the
older root `ui/main.json`). With multiple scenes, select one using `--scene PATH`,
relative to the project. This previews only that scene; omit `--scene` to run the
PC backend and its compiled application behavior.

Dependency direction is `main -> app_tuner -> ESP-GSP`, `main -> app_pitch`,
and `main -> app_display -> BSP/ESP-GSP`. No application component depends on
`main` or on its sibling. Public headers live in `include/`; private state stays
in implementation files. Each component README includes its contract and usage.

The tuner uses no Wi-Fi, accounts or stored configuration.
[`AGENTS.md`](AGENTS.md) carries the project conventions.

When adding behavior, keep `main` as a composition root. Add cohesive `app_*`
components only for independent responsibilities, declare public/private CMake
dependencies explicitly, and keep the graph acyclic. Avoid cross-module globals;
pass handles, context and value snapshots. Document every public symbol with a
Doxygen `/** */` comment that states its purpose, parameters, preconditions (such as
NULL) and results. Put the component-wide ownership, lifecycle, threading and timeout
contracts in the component README; document units and ranges beside fields.
Third-party dependencies retain upstream names. Pins and workspace overrides live
in `main/idf_component.yml` and the root CMake configuration. Apply local patches
in a dedicated dependency checkout and select it with `override_path`; never edit
`managed_components/` in place.

Projects created with older templates may need to register their local Iris
checkout explicitly so ESP-IDF trusts its `idf.py` extension. Before
`include("${MOSAICO_UTILS_ROOT}/mosaico-tools/cmake/mosaico_idf_project.cmake")`, add:

```cmake
set(MOSAICO_ESP_IRIS_ROOT "${MOSAICO_UTILS_ROOT}/ESP-Iris")
list(APPEND EXTRA_COMPONENT_DIRS "${MOSAICO_ESP_IRIS_ROOT}/components/esp_iris")
```

For a separate Iris checkout, set `MOSAICO_ESP_IRIS_ROOT` to its actual path,
matching `main/idf_component.yml`. Then run `idf.py reconfigure` in the activated
ESP-IDF environment and retry `mosaico.py iris system-update` from the workspace.

Architecture and API semantics require code review; formatter/static-analysis
success alone does not establish those contracts.

## Unit tests and coverage

`tests/` holds host unit tests for the plain C modules `app_pitch`, `window_assembler`,
`motor_mute`, `tuner_model` and `tuner_screen`, and for the screen controller `app_tuner`
against the fake GSP in `tests/stubs/`; they need no board and no ESP-IDF. CI runs them on
every pull request with clang and gcc. The workspace's Python tests also check the screen's
glyph tables and text contrast against `ui/main.json`. From the workspace root:

```sh
make test                          # Python tests, then these tests with cc
make -C projects/tuner/tests CC=gcc
make coverage                      # clang coverage of the five modules and the controller
```

The tests build with AddressSanitizer and UndefinedBehaviorSanitizer; with clang
they also check Doxygen comments with `-Wdocumentation`. `make coverage` prints the
`llvm-cov` report for those six files (test files excluded) and fails if line
coverage is below `COVERAGE_MIN` in `tests/Makefile`, now 99%. The minimum only
goes up. On macOS it uses `xcrun llvm-cov`; set `COV_CC`, `LLVM_PROFDATA` and
`LLVM_COV` to use another LLVM release.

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

- Analysis of one window takes about 11 ms, 21 ms at most (limit 64 ms). With the screen
  update included (#6), the longest reading while bass strings sounded took 19.0 ms.
- No audio was lost in about two hours of logging.
- The quiet room reads RMS 0.004 to 0.010, above the 0.003 level threshold, so the
  clarity threshold rejects most room noise.
- In silence the room also gives short bursts (0.5 to 1.5 s) read at 51 to 59 Hz,
  RMS 0.006 to 0.034, clarity 0.81 to 0.92. They are not a steady mains hum: the
  frequency wanders. Since #9, readings below 70 Hz need RMS 0.012 and clarity 0.90
  (clarity not required from RMS 0.05 up), which on the logs rejected 71 of 72 such
  readings and kept 365 of 381 bass readings. On the board, 15 minutes without playing
  gave no reading below 70 Hz.
- With the readings on the screen (#6), the open bass strings E1, A1, D2 and G2 show the
  right note and octave. They were played quietly (RMS 0.012 to 0.023) and each note
  stayed for only about 0.3 to 0.5 s. On E1 and A1 the rule for low notes rejects much of
  the decay: it kept 9 of 28 readings with clarity 0.80 or more (#10).
- The guitar strings have not been logged with the readings on the screen yet.
- Open issues: occasional octave errors.
