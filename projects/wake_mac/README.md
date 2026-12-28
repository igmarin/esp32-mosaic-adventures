# Wake the Mac

When I come back to my desk, the Mac's screen is already on: the board notices me with its
motion sensor and presses one key that types nothing. I still unlock the Mac myself. The
[design](../../docs/superpowers/specs/2026-12-22-wake-mac-design.md) has the goals, limits and
risks.

**It cannot wake the Mac yet.**

## What exists today

```mermaid
flowchart LR
    PIR["Motion sensor"] --> P["app_presence"]
    P --> LOG["Log lines only"]
    MAIN["main"] -->|"starts, sends no data"| UI["app_wake screen"]
    P -.->|"planned #32"| UI
    P -.->|"planned #32"| KEY["Planned #30: Bluetooth wake key"]
    KEY -.->|"planned"| MAC["Mac display on"]
```

- The [sensor is read](components/app_presence/README.md) and its changes are logged. This has
  not been checked on the board, and its times are provisional until it is measured.
- The [status screen](components/app_wake/README.md) shows "Not paired" and "No sensor", because
  nothing feeds it. The simulator shows the other states with scripted values.
- There is no Bluetooth and no key is sent.
- While away, the screen turns [black with dim text](components/app_wake/README.md#dimming-while-away),
  so it should not light a dark room (not checked on the board).

[`main`](main/README.md) starts the parts and uses
[`app_display`](components/app_display/README.md) for the screen. Components do not use each
other. The app uses no Wi-Fi or accounts and stores no configuration. Its
[safety rules](AGENTS.md) limit it to the wake key.

## Still to do

| Task | Issue |
|---|---|
| Finish the [Bluetooth keyboard test](../../docs/superpowers/specs/2026-12-22-wake-mac-design.md#bluetooth-keyboard-test): it turns the display on but does not wake a sleeping Mac; more tries after an hour without use are left | [#26](https://github.com/igmarin/esp32-mosaic-adventures/issues/26) |
| Measure the motion sensor | [#27](https://github.com/igmarin/esp32-mosaic-adventures/issues/27) |
| Check the sensor reading on the board | [#29](https://github.com/igmarin/esp32-mosaic-adventures/issues/29) |
| Send the wake key | [#30](https://github.com/igmarin/esp32-mosaic-adventures/issues/30) |
| Owner's approval of the screen, and its board check | [#31](https://github.com/igmarin/esp32-mosaic-adventures/issues/31) |
| Connect the parts | [#32](https://github.com/igmarin/esp32-mosaic-adventures/issues/32) |

## Run it

Do the [setup](../../README.md#setup) first. Run `reconfigure` once before the simulator. The headless run
should print `last_error=0`. `system-update` builds and installs. From the workspace root:

```sh
(cd projects/wake_mac && . ~/esp/esp-idf/export.sh && idf.py reconfigure)
python3 mosaico.py project sim --project projects/wake_mac --interactive
python3 mosaico.py project sim --project projects/wake_mac --headless --duration 15
python3 mosaico.py iris system-update --project projects/wake_mac
python3 mosaico.py iris logs --project projects/wake_mac --timeout 30
```

Only on a blank or unverified board, before the first install:

```sh
python3 mosaico.py recover --project projects/wake_mac
```

The board holds one app, so installing this one replaces the one that is there. To go back to the tuner, run
`system-update` with `--project projects/tuner`. For the optional UART or USB Serial/JTAG link,
see the [tuner README](../tuner/README.md#optional-uart-or-usb-serialjtag-link).

## Tests

```sh
make -C projects/wake_mac/tests
make -C projects/wake_mac/tests coverage
```

New component sources and headers are picked up automatically. In
[`tests/Makefile`](tests/Makefile), add a new include directory to `MODULE_INCLUDES`, and a source
that needs ESP-IDF or GSP to the list left out of `MODULE_SRCS`. A screen controller tested against
the fake GSP also goes in `CONTROLLER_SRCS`, and its test in `CONTROLLER_TESTS`.
[`tests/c/stubs/esp_gsp.h`](../../tests/c/stubs/esp_gsp.h) and the screen's setters in
`tests/stubs/` only declare the fake: each controller test implements the functions it calls, as
`test_app_wake.c` does. See [Checks](../../README.md#checks).
