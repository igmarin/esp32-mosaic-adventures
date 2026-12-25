# Tuner: main

Starts the board and connects the parts: the audio tasks, the vibration motor and the screen.
The logic lives in the components; `main.c` documents each function.

## Audio to screen

```mermaid
flowchart LR
    subgraph CAP["capture_task, priority 6"]
        MIC["Microphone, 8 ms blocks"]
    end
    subgraph AUD["audio_task, priority 5"]
        direction TB
        WA["window_assembler"] --> DET["app_pitch_detect"] --> MOD["tuner_model"]
    end
    subgraph REN["GSP render task"]
        direction TB
        TIM["25 ms timer"] --> SCR["Screen"]
    end
    CAP --> BUF["Stream buffer"] --> AUD
    AUD --> BOX["Mailbox: latest view"] --> REN
    AUD -->|"vibrate"| MOT["Motor"]
```

- Capture reads 48 kHz stereo at 30 dB gain and never analyzes. The buffer holds 4 readings
  (64 ms each), in PSRAM.
- A block is lost if the buffer is full or a read fails. A block with motor noise is dropped.
  The next block sent carries both counts.
- After a gap the [window restarts](../components/app_pitch/README.md#window-assembler). Until it
  is full again, the screen keeps the last note. Lost blocks log an `Audio gap` warning. Blocks
  dropped for the motor log `Motor noise`.
- A drawing error is logged once and does not stop the task.

## Buzz

```mermaid
sequenceDiagram
    participant A as audio_task
    participant C as capture_task
    participant M as Motor
    participant T as esp_timer
    A->>C: deadline = motor running
    A->>M: on
    A->>T: start 80 ms timer
    Note over C: reads and drops every block
    T->>M: off
    T->>C: deadline = stop + tail
    Note over C: drops until the deadline
    C->>A: next block, with the gap count
    Note over A: restarts the window
```

The first new reading comes about 0.56 s after the buzz starts.
Each buzz that starts logs `In tune: buzz`.
A buzz request during a buzz is ignored. Blocks already in the buffer were captured before the
motor started, so they are analyzed. The times are in
[motor mute](../components/app_pitch/README.md#motor-mute), which holds the sequence and its
retries; `main.c` passes it the ESP calls and logs. The acceptance check on the board is
pending ([#7](https://github.com/igmarin/esp32-mosaic-adventures/issues/7)).

## Startup order

1. NVS and Recovery.
2. I2C bus and 3.3 V rail, once. The microphone and display both use them, and the BSP does not
   lock them.
3. Motor, then the audio tasks. They start before the UI, so readings can be logged even if the
   display fails.
4. UI bundle, display, screen mirror, GSP, tuner screen.

## When something fails

| Failure | Result |
|---|---|
| Microphone stops delivering | The last note stays up about 30 s: 25 reads in a row each wait 1 s, with a 200 ms pause between them. Then the screen clears and the audio tasks end. If the reads fail at once, this takes about 6 s. Both times are calculated, not measured |
| Motor or timer setup | `Vibration unavailable`; no buzzes |
| Buzz cannot start | `Buzz failed`; the motor is switched off |
| Motor cannot be stopped | `Motor not stopped`; retried every 80 ms with the microphone muted, so the screen keeps the last note. If a retry cannot be scheduled, capture resumes although the motor may still run |
| NVS | Logged; Recovery still starts. NVS is never erased |
| Any step of 4 | Logged; `app_main()` returns. Recovery stays reachable |
| Recovery start (`iris_ota_support_start()`) | This shared code uses `ESP_ERROR_CHECK`: it aborts and the board reboots |

`app_main()` itself never aborts. A failed audio task or setup ends only the audio tasks.

## Logs

`CONFIG_TUNER_LOG_READINGS` (menu "Tuner", default off) logs every reading:

```text
rms=... clarity=... hz=... note=A2 cents=-3 ms=... total_ms=...
```

- `hz=0` means nothing was detected. `note=--1` means the screen shows no note.
- `ms` is detection time. `total_ms` adds the model and `app_tuner_show()`, not the drawing.
  Both must stay well under 64 ms.

Each audio task also logs its stack high-water mark once, after 100 readings.
