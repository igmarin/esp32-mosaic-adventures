# Working in this repository

Rules for people and coding agents. Setup and commands are in [README.md](README.md).

## Start here

1. Read the issue you are going to work on. Each one says where to start, how to check it and what it depends on.
2. For the overall state and order, read the status issue: [#22](https://github.com/igmarin/esp32-mosaic-adventures/issues/22).
3. Read the README of every component you touch, and the app's own `AGENTS.md` if it has one.

## Workflow

- One branch and one reviewed pull request per issue. Never commit to `main`.
- Write `Refs #N` in the pull request while a board check is still pending, and `Closes #N` only when every acceptance criterion is met.
- `make lint`, `make test` and `make coverage` pass before every push. Line coverage never goes below `COVERAGE_MIN`.
- Tests and documentation are part of the change, not a follow-up.
- Report what was measured on the board and what was not. A build or the simulator does not prove a board behavior.

## Code

- Code, comments, documentation, commits and screen text are in English.
- Keep logic in plain C modules that build on a computer without ESP-IDF, and test it there. `main` only connects parts.
- Document every public C type and function with Doxygen, and every Python module, class and function with a docstring.
- Never edit `submodule/` or `managed_components/`.

## Board

There is one board, so only one session can install or read logs at a time. It holds one app: installing another replaces it. Ask the owner before installing firmware, and say in the issue what you left installed.

- Install and read logs only with `mosaico.py iris`. Flashing a vendor example with `idf.py flash` can overwrite the recovery system.
- Never erase NVS and never format the NAND automatically.
- If an install ends with `outcome_unknown`, look at the screen and the USB cable before installing again.

## Privacy

This repository is public. Never commit or paste into issues: passwords, tokens, `.env` files, Bluetooth or network addresses, device ids, photos, face data or recorded audio.
