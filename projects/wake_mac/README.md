# Wake the Mac

When I come back to my desk, the Mac's screen is already on: the board notices me with its
motion sensor and presses one key that types nothing. I still unlock the Mac myself. The
[design](../../docs/superpowers/specs/2026-12-22-wake-mac-design.md) has the goals, the limits
and the risks.

**State:** the app has its status screen and
[reads the motion sensor](components/app_presence/README.md), but the two are not connected yet:
the sensor only logs its changes, and on the board the screen shows "Not paired" and "No sensor".
It does not use Bluetooth or send any key. The sensor reading has not been checked on the board,
and its times are provisional until the sensor is measured. The simulator shows the other screen
states with scripted values.

The screen says whether the Mac is connected, whether you are there and how long ago the last
wake key was sent, and it has a pause button. While away it turns black with dim text, so it
should not light a dark room (not checked on the board); see
[app_wake](components/app_wake/README.md#dimming-while-away).

| Still to do | Issue |
|---|---|
| Test whether a Bluetooth keyboard can wake the Mac | [#26](https://github.com/igmarin/esp32-mosaic-adventures/issues/26) |
| Measure the motion sensor | [#27](https://github.com/igmarin/esp32-mosaic-adventures/issues/27) |
| Check the motion sensor reading on the board | [#29](https://github.com/igmarin/esp32-mosaic-adventures/issues/29) |
| Send the wake key | [#30](https://github.com/igmarin/esp32-mosaic-adventures/issues/30) |
| Owner's approval of the status screen and its check on the board | [#31](https://github.com/igmarin/esp32-mosaic-adventures/issues/31) |
| Connect the parts | [#32](https://github.com/igmarin/esp32-mosaic-adventures/issues/32) |

## Commands

From the workspace root (see the [root README](../../README.md#setup) for ESP-IDF):

```sh
python3 mosaico.py project sim --project projects/wake_mac --interactive
python3 mosaico.py project sim --project projects/wake_mac --headless --duration 15   # expect last_error=0
python3 mosaico.py iris system-update --project projects/wake_mac                     # build and install
python3 mosaico.py iris logs --timeout <seconds>
```

The board holds one app, so installing this one replaces the one that is there. To go back to
the tuner, run `python3 mosaico.py iris system-update --project projects/tuner`. On a blank or
unverified board, run `python3 mosaico.py recover` before the first install.

The optional `sdkconfig.uart.defaults` and `sdkconfig.usj.defaults` add an ESP-Iris link over
UART or USB Serial/JTAG; the [tuner README](../tuner/README.md) shows how to build with them.

## Parts

- `main`: device startup only. It connects the parts.
- `components/app_wake`: the screen. The plain C `wake_screen` has its texts and colors,
  `app_wake.c` draws them and handles the buttons, `ui/main.json` is the scene and `host/` runs
  it in the simulator.
- `components/app_display`: BSP-to-GSP display and optional touch.
- `components/app_presence`: reads the Interaction module's motion sensor. The plain C
  `presence_model` and `presence_sensor` decide away, arrival, present and no sensor.

Dependency direction is `main -> app_wake -> ESP-GSP`, `main -> app_display -> BSP/ESP-GSP` and
`main -> app_presence -> Interaction module driver`.
No component depends on `main` or on another application component.
[`AGENTS.md`](AGENTS.md) has the rules for changing the app.

The app uses no Wi-Fi and no accounts, and it stores no configuration.

## Unit tests and coverage

`tests/` holds the host unit tests of the plain C modules; they need no board and no ESP-IDF.
From the workspace root:

```sh
make -C projects/wake_mac/tests            # or: make test, for every app
make -C projects/wake_mac/tests coverage   # or: make coverage, for every app
```

The tests build with AddressSanitizer and UndefinedBehaviorSanitizer; with clang they also
check Doxygen comments with `-Wdocumentation`. A new module goes into `MODULE_SRCS`,
`MODULE_HEADERS` and `MODULE_INCLUDES` in [`tests/Makefile`](tests/Makefile). Coverage fails
below `COVERAGE_MIN` in that file, now 98%. The minimum only goes up.
