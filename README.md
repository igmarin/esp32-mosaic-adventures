# ESP32 Mosaic Adventures

Apps for Espressif's [ESP-Mosaico](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s31/esp-mosaico/user_guide.html), built by Claude and me.

## Apps

| App | What it does | Status |
|---|---|---|
| Tuner | Chromatic tuner for guitar and bass, using the board's microphone | In progress: pitch detection, microphone check and simulator screen done; wiring readings to the screen on the board is next |
| Wake the Mac | Notices when I approach and turns the Mac's display on | [Design draft](docs/superpowers/specs/2026-12-22-wake-mac-design.md), waiting for approval |

## Hardware

- **Board:** ESP-Mosaico (ESP32-S31) with a 480 × 480 touch display, microphone, speaker and vibration motor.
- **Camera module:** works in the left slot only.
- **Interaction module:** motion sensor (PIR), light sensor, LEDs and buttons. Works in either slot.

Power the board off before inserting or removing a module.

## Layout

| Path | Contents |
|---|---|
| `projects/` | The apps, one folder each (`tuner`) |
| `mosaico.py` | Command to create, simulate and install apps |
| `.mosaico.json` | Configuration read by that command |
| `tests/` | Python unit tests for `mosaico.py` |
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

`doctor` reports what is still missing. Building also requires ESP-IDF; instructions will come with the first app.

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

`make coverage` prints the line coverage of the tuner's plain C modules
(`app_pitch.c`, `tuner_model.c`) and fails if it is below `COVERAGE_MIN` in
`projects/tuner/tests/Makefile`, now 98%. The minimum only goes up: when coverage
rises, raise it; never lower it to make a change pass. On macOS the target uses
`xcrun llvm-cov`; elsewhere it uses `clang`, `llvm-profdata` and `llvm-cov` from
`PATH`. Override them with `COV_CC`, `LLVM_PROFDATA` and `LLVM_COV`, all from the
same LLVM release.

## If the board does not start

1. Power it off and connect it to the computer with a USB data cable.
2. Hold **BOOT** (left of the USB-C port), press **POWER** once, then release **BOOT**.
3. Open the [official updater](https://mosaico.espressif.com/firmware-update/), connect the board and install the recommended Vibe Mode version. This may erase the data on the board.
4. When it finishes, press **POWER** to turn the board on.

## Secrets and private data

This repository is public. Never commit Wi-Fi passwords, `.env` files, or face photos and recognition data.

## License

[MIT](LICENSE)
