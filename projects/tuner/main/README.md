# main: device composition root

Initializes platform services, starts Recovery, prepares the vibration motor, starts the
audio tasks, loads the UI bundle, prepares the display, starts GSP and attaches the application controller,
in that order. It contains no input handling, animation or drawing rules and
exports no headers.

Audio runs in two tasks that start before the UI, so measurements work even when the
display fails. `app_main` first calls `bsp_i2c_init()` and `bsp_power_set_vcc_3v3()`
once, because the BSP's flags are not locked and the display uses them too.

- `capture_task` (priority 6) reads the microphone at 48 kHz stereo with 30 dB gain in
  8 ms blocks and puts them in a stream buffer (4 readings, in PSRAM). It never analyzes.
  If the buffer is full or a read fails, the block is lost. A block that may hold motor
  noise is read and dropped (see "Vibration" below). Both counts ride in the header of the
  next block sent. After 25 failed reads in a row it logs one error and ends.
- `audio_task` (priority 5) only moves the received bytes into a `window_assembler_t`
  (`app_pitch`), which takes 8 blocks (64 ms) per reading, decimates to 8 kHz and slides
  the window by 512 samples; the task runs `app_pitch_detect()` on each ready window. Every
  reading, found or not, goes through a `tuner_model_t` owned by this task, and the view
  goes to the screen with `app_tuner_show()`. Drawing errors, read with
  `app_tuner_last_error()`, are logged once each and never stop the task. A block that
  reports blocks left out before it restarts the window: the next reading only warms
  up the decimator and 4 more fill the window, so no window mixes audio from before and
  after a gap. Lost blocks log an `Audio gap` warning; blocks left out for the motor log
  `Motor noise` at info level. Meanwhile the model is not updated, so the screen keeps the
  last note. If capture has ended it sends silence to the screen for about a second, so a
  failed draw or timer is retried, then logs one error and ends.

The controller reaches `audio_task` through one atomic pointer. `audio_task` starts first
and loads it once per reading; until `app_main` stores it after `app_tuner_create()`
succeeds (or forever, if a UI step fails) the pointer is NULL and the views are not drawn.
The controller is never destroyed, so a loaded handle never dangles.

`CONFIG_TUNER_LOG_READINGS` (menu "Tuner", default off) adds one line per reading:
`rms=... clarity=... hz=... note=A2 cents=-3 ms=... total_ms=...`. `hz` is 0 when nothing
was detected; `note=--1` (no name, octave -1) means the screen shows no note. `ms` is
the detection time and `total_ms` detection plus model plus `app_tuner_show()`; the
drawing itself happens later on the GSP render task and is not included. Both must stay
well under the 64 ms between readings.

When either task ends, for a setup failure or the reasons above, it sets a shared stop
flag and the other task ends too: `capture_task` checks it once per block. The stream
buffer is counted as used by both tasks; each task gives up its share after its last
stream call, and the last one deletes the buffer. If `audio_task` cannot be created the
buffer is deleted at once; if `capture_task` cannot be created, `audio_task` is stopped
and deletes it.

Each task logs its stack high-water mark once, after 100 readings. Audio failures end
only the audio tasks; Recovery stays reachable. The stack lines are logged whether
`CONFIG_TUNER_LOG_READINGS` is on or off.

Private dependencies: `app_display`, `app_pitch`, `app_tuner`, the BSP
(`esp-mosaico-bsp`), Iris, Recovery, bundle loading, screen mirroring, FreeRTOS,
`esp_timer`, NVS and logging. Shared product/platform components retain their
names. Central dependency pins/overrides live in `idf_component.yml`.

ESP-IDF invokes `app_main()` once in task context; it takes no parameters and
returns after startup. Its private composition context retains only owned opaque
handles; UI/controller lifetime extends until reboot.
No startup error aborts or reboots. A failed `nvs_flash_init()` is logged and Recovery
still starts (NVS is never erased). A failure of the bundle, display, screen mirror, GSP
start or `app_tuner_create()` is logged and `app_main()` returns, leaving Recovery reachable.
Build/run the project through the workspace launcher described in the root README.

## Vibration

This has not been checked on the board yet.

When a view has `vibrate` set (once per in-tune arrival, see `tuner_model`), `audio_task`
switches the motor on and starts a one-shot `esp_timer` that switches it off 80 ms later,
so no task waits. It logs `In tune: buzz`. A request during a running buzz is ignored.

Audio that may hold motor noise is not analyzed. Before the motor starts, `audio_task`
publishes a deadline (`motor_mute.h`): the pulse, 120 ms for the motor to spin down (an
estimate, not yet measured) and 38 ms for audio still queued in the I2S DMA.
`capture_task` reads and drops every block while the motor is switched on, and every block
whose read ends before the deadline. Blocks already in the stream buffer were captured
before the motor started and are analyzed. When the timer stops the motor it sets the
deadline again from that moment. With the warm-up reading and the refill above, the first
new reading comes about 0.56 s after the buzz starts, and the screen holds the note until
then.

`app_main` sets up the motor and the timer before the audio tasks. If either fails it logs
`Vibration unavailable` and the tuner works without buzzing; a buzz that cannot start logs
`Buzz failed` and switches the motor off. A stop that fails logs `Motor not stopped` and is
retried every 80 ms, with the microphone muted meanwhile. If a retry cannot be scheduled,
capture resumes although the motor may still be running.
