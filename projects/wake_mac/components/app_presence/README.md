# app_presence

Decides when someone arrived at the desk. For now it has only the rules, in plain C; reading the
motion sensor comes with [#29](https://github.com/igmarin/esp32-mosaic-adventures/issues/29).

- `presence_model.c`: away, arrival and present from motion and time, tested in `../../tests/`.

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

## Use

```c
presence_model_t model;
presence_model_init(&model, PRESENCE_AWAY_MS_DEFAULT, PRESENCE_WARMUP_MS_DEFAULT, now_ms);

/* Then, regularly: */
presence_update_t update = presence_model_update(&model, motion, now_ms);
if (update.arrived) {
    /* Wake the Mac. */
}
```

The model uses only the standard library, allocates nothing and creates no task or timer. Use an
instance from a single task.
