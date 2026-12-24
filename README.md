# ESP32 Mosaic Adventures

Apps for Espressif's [ESP-Mosaico](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html) board, built by Claude and me.

| App | What it does | State |
|---|---|---|
| [Tuner](projects/tuner/README.md) | Chromatic tuner for guitar and bass | Works from the microphone. Wrong and false notes are still open |
| [Wake the Mac](projects/wake_mac/README.md) | Turns the Mac's display on when I approach | In progress: it cannot wake the Mac yet. [Design approved](docs/superpowers/specs/2026-12-22-wake-mac-design.md) |

```mermaid
flowchart LR
    A["An app in projects/"] --> M["mosaico.py on your computer"]
    M -->|"sim"| S["Simulator"]
    M -->|"install and logs"| B["Board (holds one app)"]
```

## Hardware

- **Board:** ESP-Mosaico (ESP32-S31) with a 480 × 480 touch display, microphone, speaker and
  vibration motor.
- **Camera module:** works in the left slot only.
- **Interaction module:** motion sensor (PIR), light sensor, LEDs and buttons. Either slot.

Power the board off before inserting or removing a module.

## Setup

You need Git 2.28 and Python 3.10, or newer.

```sh
git clone --recurse-submodules https://github.com/igmarin/esp32-mosaic-adventures.git
cd esp32-mosaic-adventures
python3 mosaico.py doctor
```

`doctor` reports what is still missing.

Firmware builds and the simulator also need ESP-IDF 6.2 or newer. The apps are developed with
this exact revision:

```sh
mkdir -p ~/esp
git clone https://github.com/espressif/esp-idf.git ~/esp/esp-idf
cd ~/esp/esp-idf
git checkout 7b9cc1ac79f865983f59bb8ff3ff43eb74ff1dbe
git submodule update --init --recursive
./install.sh esp32s31
```

Then, once per terminal (`mosaico.py` needs `IDF_PATH`, `idf.py` needs `export.sh`):

```sh
export IDF_PATH=~/esp/esp-idf
. ~/esp/esp-idf/export.sh
```

Next: [build and run the tuner](projects/tuner/README.md#run-it).

## Checks

CI runs `lint`, `test` and `coverage` on every pull request and every push to `main`; `format`
runs only on your computer. Locally you need clang with its LLVM tools, the `esp-mosaico-utils`
submodule and the pinned linters. `make lint` and `make format` need `clang-format` 18 or later
(or `xcrun clang-format` on macOS).

Get the submodule, then install `ruff` and `clang-format` in a venv:

```sh
git submodule update --init submodule/esp-mosaico-utils
python3 -m pip install -r requirements-dev.txt
```

```sh
make lint
make format
make test
make test CC=gcc
make coverage
```

- `lint` checks style and docstrings and changes nothing. `format` rewrites files.
- `test` runs the Python and C unit tests. CI runs the C tests with both clang and gcc.
- `coverage` measures C coverage with clang and fails below the minimum.
- The C tests need no board and no ESP-IDF. Warnings are errors, any address or
  undefined-behavior sanitizer report fails the test, and clang also checks Doxygen comments.
- Every app needs a `tests/Makefile`, or `make test` and `make coverage` fail. It leaves out the
  component sources that need ESP-IDF or GSP and includes the shared rules in
  [`tests/unit.mk`](tests/unit.mk). Every other `.c` file under `components/`, subfolders too,
  is measured, and a left-out screen controller is too when listed in `CONTROLLER_SRCS`.
  `coverage` fails if a source to be measured is in no test binary. `make test` builds into a
  folder named after `CC`, under the app's `tests/build/`.
- The minimum is `COVERAGE_MIN` in each app's `tests/Makefile`. It only goes up.
- Coverage uses `xcrun llvm-cov` on macOS, and `clang`, `llvm-profdata` and `llvm-cov`
  elsewhere. Override with `COV_CC`, `LLVM_PROFDATA` and `LLVM_COV` from one LLVM release.

A second CI job builds the firmware and runs the simulator. To run it, initialize both
submodules and activate ESP-IDF ([Setup](#setup)):

```sh
python3 scripts/ci_firmware.py build
python3 scripts/ci_firmware.py sim
```

`build` builds every app for `esp32s31`. `sim` runs every app with a host backend, headless, for 15 s.

CI fails when:

- The build fails, or warns about an app's `main/` or `components/`. An incremental build hides
  old warnings, so delete the app's `build/` folder to match CI.
- The simulator prints no `last_error=`, or a value that is not `0`. `sim` needs a build first
  and does not run `main.c`.
- The build rewrites `dependencies.lock`, or creates one that was not committed.

`IDF_REVISION` in `.github/workflows/ci.yml` must match the revision above; `make test` checks
it. CI does not use a published container: with `espressif/idf:v6.2-beta1` the tuner's
bootloader is too large for its partition table.

## If the board does not start

1. Power it off and connect it to the computer with a USB data cable.
2. Hold **BOOT** (left of the USB-C port), press **POWER** once, then release **BOOT**.
3. Open the [official updater](https://mosaico.espressif.com/firmware-update/), connect the board and install the recommended Vibe Mode version. This may erase the data on the board.
4. When it finishes, press **POWER** to turn the board on.

Read the [board rules](AGENTS.md#board) before you install firmware.

## Repository

- `projects/`: the apps. `docs/superpowers/`: designs and plans.
- `submodule/`: Espressif's [tools](https://github.com/esp-mosaico/esp-mosaico-utils) and
  [board support code](https://github.com/esp-mosaico/esp-mosaico-bsp), at exact versions and
  under their own licenses.

## Work in progress

Tasks are [GitHub issues](https://github.com/igmarin/esp32-mosaic-adventures/issues), ordered on
the [project board](https://github.com/users/igmarin/projects/16) (visible to its owner only).
To continue in a new session, read [AGENTS.md](AGENTS.md) and the
[status issue](https://github.com/igmarin/esp32-mosaic-adventures/issues/22).

## Privacy

This repository is public. Never commit Wi-Fi passwords, `.env` files, or face photos and
recognition data. The full list is in [AGENTS.md](AGENTS.md#privacy).

## License

[MIT](LICENSE)
