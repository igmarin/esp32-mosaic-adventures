# app_presence

Decides when someone arrived at the desk, from the motion sensor of the Interaction module.

- `presence_model.c`: away, arrival and present from motion and time, tested in `../../tests/`.
- `presence_sensor.c`: what each read of the sensor means, including no sensor and failed reads,
  tested in `../../tests/`.
- `app_presence.c`: opens the module and reads it in its own task.

## Rules

1. After a start or restart the state is **present**, so a restart is never an arrival.
2. Motion during the sensor's warm-up is ignored.
3. **Away** after the away time without motion, counted from the last motion, or from the end of
   the warm-up when there was none. At exactly the away time the state is already away.
4. Motion while away is one **arrival**. More motion only restarts the away time.

| Time | Default | Status |
|---|---|---|
| Away | `PRESENCE_AWAY_MS_DEFAULT`, 5 minutes | Provisional until [#27](https://github.com/igmarin/esp32-mosaic-adventures/issues/27) measures the sensor |
| Warm-up | `PRESENCE_WARMUP_MS_DEFAULT`, 60 s | A guess, not measured: provisional until #27 |

Both are arguments of `presence_model_init()`.

## Limits

- A PIR sees movement, not a person sitting still. Someone reading can count as away, and the next
  movement is then an arrival.
- It cannot tell who moved: a person, a pet or a curtain look the same.
- A signal stuck high keeps the state present, so there is at most one arrival and then none.
- An arrival is reported in one update and not kept. There is no pause or connection here: the
  caller decides whether to act on it, and drops it when it cannot.
- The away time must be longer than the time between updates, and updates must be less than one
  wrap of the millisecond counter (about 49 days) apart. The counter may wrap.

## Reading the sensor

`app_presence_start()` starts the `presence` task. It opens the module in either slot, with the
LEDs off and the buttons in plain GPIO mode, reads it every `APP_PRESENCE_POLL_MS_DEFAULT`
(100 ms, provisional until [#27](https://github.com/igmarin/esp32-mosaic-adventures/issues/27))
and runs the rules above. The warm-up starts at the first good read.

| What happens | Reading |
|---|---|
| Module missing when the task starts, or not opened within 5 s | One "no sensor" reading, then the task ends |
| Module removed | "No sensor", then the task closes the module and ends |
| A read fails | The last reading again, without the arrival |
| Reads fail for `PRESENCE_SENSOR_GAP_MS` (1 s) | "No sensor"; reads slow to one a second, because the driver logs each failure; the next good read starts the rules again |

A reading with no sensor never has motion or an arrival. After the task ends, no more readings
come: a module put back is found only by a restart. Power the board off before inserting or
removing the module.

The app tolerates a module removed while it runs, although this is not checked on the board. The
module manager notices it after three probes, about 750 ms. Until then the reads succeed, and the
pull-down on the motion pin should keep it low.

The task logs `motion=0` or `motion=1` when the level changes, and `No sensor`.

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

`main` starts it after the screen, with no callback for now
([#32](https://github.com/igmarin/esp32-mosaic-adventures/issues/32) connects it). The display
and the module share the 3.3 V rail, and the BSP does not lock it, so start it only when the
display is up. A screen that fails to start therefore also leaves the sensor unread.

## Task, stack and ownership

| Task | Stack | Priority | Owner |
|---|---|---|---|
| `presence` | 4096 bytes | 3 | this component |
| `module_scan`, `module_event` | 4096 bytes each | 5 | the BSP's module manager, started by the open |

- The `presence` task alone holds the module handle and the rules; nothing else calls the module.
- `app_presence_start()` copies the configuration. `on_reading` runs on the `presence` task, must
  not block, and gets a reading that is valid only during the call.
- How much of the stack is used has not been measured on the board. The task logs its high-water
  mark once, after 100 reads.

## Using the rules alone

```c
presence_model_t model;
presence_model_init(&model, PRESENCE_AWAY_MS_DEFAULT, PRESENCE_WARMUP_MS_DEFAULT, now_ms);

/* Then, regularly: */
presence_update_t update = presence_model_update(&model, motion, now_ms);
if (update.arrived) {
    /* Wake the Mac. */
}
```

`presence_model` and `presence_sensor` use only the standard library, allocate nothing and create
no task or timer. Use each instance from a single task.
