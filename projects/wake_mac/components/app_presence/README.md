# app_presence

Decides when someone arrived at the desk, using the motion sensor of the Interaction module.

- `presence_model.c`: present, away and arrival, from motion and time.
- `presence_sensor.c`: what each read means, including failed reads.
- `app_presence.c`: opens the module and reads it in its own task.

The first two are tested in `../../tests/`.

## States

```mermaid
stateDiagram-v2
    state "No sensor" as NoSensor
    state "Sensor read OK" as Sensing {
        state "Warm-up, reports present" as WarmUp
        [*] --> WarmUp
        WarmUp --> Present : after 60 s
        Present --> Away : 5 min without motion
        Away --> Present : motion, one arrival
    }
    state "No sensor until restart" as Stopped
    [*] --> NoSensor
    NoSensor --> Sensing : good read
    Sensing --> NoSensor : reads fail for 1 s
    NoSensor --> Stopped : module missing or removed
    Sensing --> Stopped : module removed
```

- A start or restart begins as present, so it is never an arrival. Motion during warm-up is
  ignored.
- The away time counts from the last motion, or from the end of warm-up if there was none.
- An arrival is an event, not a state: reported once and not kept.
- One failed read repeats the last reading, without the arrival.

| Time | Default | Status |
|---|---|---|
| Away | `PRESENCE_AWAY_MS_DEFAULT`, 5 minutes | Provisional until [#27](https://github.com/igmarin/esp32-mosaic-adventures/issues/27) |
| Warm-up | `PRESENCE_WARMUP_MS_DEFAULT`, 60 s | A guess, not measured; provisional until #27 |
| Poll | `APP_PRESENCE_POLL_MS_DEFAULT`, 100 ms | Provisional until #27 |

## Limits

- A PIR sees movement, not a person sitting still. Someone reading can count as away, and the
  next movement is then an arrival.
- It cannot tell a person from a pet or a curtain.
- A signal stuck high keeps the state present: at most one arrival.
- There is no pause or connection here. The caller decides whether to act on an arrival, and
  drops it when it cannot.

## The module

- It works in either slot. The LEDs stay off and the buttons are plain GPIO.
- If it is missing, or not opened within 5 s, the task reports "No sensor" once and ends. A module
  put back is found only by a restart. Power the board off before inserting or removing it.
- Removal while running is tolerated, but not checked on the board. The module manager notices
  after three probes, about 750 ms. Until then reads succeed, and the pull-down on the motion pin
  should keep it low.
- While reads keep failing ("No sensor" after 1 s), they slow to one a second, because the driver
  logs each failure.
- The task logs `motion=0` or `motion=1` on a change, and `No sensor`.

## Use

```c
static void on_reading(const presence_reading_t *reading)
{
    if (reading->arrived) {
        /* Wake the Mac. */
    }
}

app_presence_config_t config = APP_PRESENCE_CONFIG_DEFAULT();
config.on_reading = on_reading;
ESP_ERROR_CHECK_WITHOUT_ABORT(app_presence_start(&config));
```

Start it only after the display is up: they share the 3.3 V rail, and the BSP does not lock it.
`main` passes no callback yet
([#32](https://github.com/igmarin/esp32-mosaic-adventures/issues/32)).

`presence_model` and `presence_sensor` also work alone: standard library only, no allocation,
task or timer. Use each instance from one task.

## Task, stack and ownership

| Task | Stack | Priority | Owner |
|---|---|---|---|
| `presence` | 4096 bytes | 3 | This component |
| `module_scan`, `module_event` | 4096 bytes each | 5 | The BSP's module manager, started by the open |

- Only the `presence` task holds the module handle and the rules.
- `app_presence_start()` copies the configuration. `on_reading` runs on the `presence` task, must
  not block, and its reading is valid only during the call.
- Stack use has not been measured on the board. The task logs its high-water mark after 100
  reads.
