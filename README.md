# ESP32 Mosaic Adventures

Apps for Espressif's [ESP-Mosaico](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html), built by Claude and me.

## Apps

| App | What it does | Status |
|---|---|---|
| Tuner | Chromatic tuner for guitar and bass, using the board's microphone | In progress: the screen follows the microphone; checking every open string on the board is next |
| Wake the Mac | Notices when I approach and turns the Mac's display on | [Design approved](docs/superpowers/specs/2026-12-22-wake-mac-design.md). [In progress](projects/wake_mac/README.md): it cannot wake the Mac yet |

## Hardware

- **Board:** ESP-Mosaico (ESP32-S31) with a 480 × 480 touch display, microphone, speaker and vibration motor.
- **Camera module:** works in the left slot only.
- **Interaction module:** motion sensor (PIR), light sensor, LEDs and buttons. Works in either slot.

Power the board off before inserting or removing a module.

## Layout

| Path | Contents |
|---|---|
| `projects/` | The apps, one folder each (`tuner`, `wake_mac`) |
| `mosaico.py` | Command to create, simulate and install apps |
| `.mosaico.json` | Configuration read by that command |
| `AGENTS.md` | Rules for working in this repository, for people and coding agents (`CLAUDE.md` points to it) |
| `docs/superpowers/` | Design documents (`specs/`) and implementation plans (`plans/`) |
| `scripts/ocr-review.sh` | Optional local code review; its header lists what it needs |
| `tests/` | Python unit tests for `mosaico.py`, `scripts/ci_firmware.py` and the tuner's scene and fonts |
| `scripts/ci_firmware.py` | The firmware build and simulator checks that CI runs |
| `Makefile` | `make lint`, `make format`, `make test` and `make coverage` |
| `requirements-dev.txt` | Pinned linter versions |
| `.github/workflows/` | GitHub Actions workflows, including the CI checks |
| `ruff.toml` | Python lint and format rules, with docstrings required |
| `.clang-format` | C format rules |
| `.clang-format-ignore` | Template code that the C formatter skips |
| `submodule/esp-mosaico-utils` | [Espressif's tools](https://github.com/esp-mosaico/esp-mosaico-utils) |
| `submodule/esp-mosaico-bsp` | [Board support code](https://github.com/esp-mosaico/esp-mosaico-bsp) |

The submodules point to exact versions of Espressif's code, which keeps its own licenses.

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

`mosaico.py` finds it through `IDF_PATH`; `idf.py` also needs its environment, once per terminal:

```sh
export IDF_PATH=~/esp/esp-idf   # for mosaico.py
. ~/esp/esp-idf/export.sh       # for idf.py
```

Each app's README has its build, simulator and install commands. Start with the
[tuner](projects/tuner/README.md).

## Work in progress

Tasks are [GitHub issues](https://github.com/igmarin/esp32-mosaic-adventures/issues), ordered on the
[project board](https://github.com/users/igmarin/projects/16)
(visible to its owner only). To continue in a new session, read [AGENTS.md](AGENTS.md) and the
[status issue](https://github.com/igmarin/esp32-mosaic-adventures/issues/22). Each app has a design
document in `docs/superpowers/specs/`.

## Checks

CI runs these same checks on every pull request and on every push to `main`
(`.github/workflows/ci.yml`). To run them locally you need the `esp-mosaico-utils`
submodule (the `mosaico.py` tests use it), clang with its LLVM tools, and the
pinned linters. `make lint` and `make format` need `clang-format` 18 or later (or
`xcrun clang-format` on macOS) and stop with a message when it is missing or older:

```sh
git submodule update --init submodule/esp-mosaico-utils
python3 -m pip install -r requirements-dev.txt   # ruff and clang-format, in a venv
```

```sh
make lint          # style and docstring checks; changes nothing
make format        # rewrite files to match the style
make test          # Python and C unit tests
make test CC=gcc   # the C unit tests with gcc (CI runs both clang and gcc)
make coverage      # C unit tests with clang coverage; fails below the minimum
```

Python needs a docstring on every module, class and function. C needs a Doxygen
`/** ... */` comment on every public type and function; `-Wdocumentation` rejects
malformed ones when the unit tests build with clang.

`make test` and `make coverage` run the unit tests of every app under `projects/`; an app
without `tests/Makefile` makes them fail.

A second CI job builds the firmware and runs the simulator. To run the same two steps,
initialize both submodules and activate ESP-IDF as in [Setup](#setup):

```sh
python3 scripts/ci_firmware.py build   # every app under projects/, for esp32s31
python3 scripts/ci_firmware.py sim     # 15 s headless run of every app with a host backend
```

`build` fails on a build error, or on a compiler warning from an app's `main/` or
`components/`. An incremental build does not repeat the warnings of files it did not
recompile, so delete the app's `build/` folder for the same answer as CI. `sim` needs a
build first, and fails unless the host backend prints `last_error=` and every value is `0`.
The simulator does not run `main.c`.

CI also fails if the build rewrites an app's `dependencies.lock`, or creates one that was not
committed.

CI installs the ESP-IDF revision in [Setup](#setup) and caches it. When that revision changes,
change `IDF_REVISION` in `.github/workflows/ci.yml` too; `make test` fails if they differ. A
published container is not used: none has that revision, and with `espressif/idf:v6.2-beta1`
the tuner's bootloader is too large for its partition table.

`make coverage` prints the line coverage of each app's host-tested C files (`MODULE_SRCS` in its
`tests/Makefile`; the tuner's include the screen controller `app_tuner.c`, tested against a fake
GSP) and fails if it is below `COVERAGE_MIN` in that file, now 99% for the tuner and 98% for
`wake_mac`. The minimum only goes up: when coverage rises, raise it; never lower it to make a
change pass. On macOS the target uses `xcrun llvm-cov`; elsewhere it uses `clang`,
`llvm-profdata` and `llvm-cov` from `PATH`. Override them with `COV_CC`, `LLVM_PROFDATA` and
`LLVM_COV`, all from the same LLVM release.

## If the board does not start

1. Power it off and connect it to the computer with a USB data cable.
2. Hold **BOOT** (left of the USB-C port), press **POWER** once, then release **BOOT**.
3. Open the [official updater](https://mosaico.espressif.com/firmware-update/), connect the board and install the recommended Vibe Mode version. This may erase the data on the board.
4. When it finishes, press **POWER** to turn the board on.

## Secrets and private data

This repository is public. Never commit Wi-Fi passwords, `.env` files, or face photos and recognition data.

## License

[MIT](LICENSE)
