# main: device composition root

Initializes platform services, starts Recovery, starts the audio tasks, loads the UI
bundle, prepares the display, starts GSP and attaches the application controller,
in that order. It contains no input handling, animation or drawing rules and
exports no headers.

Audio runs in two tasks that start before the UI, so measurements work even when the
display fails. `app_main` first calls `bsp_i2c_init()` and `bsp_power_set_vcc_3v3()`
once, because the BSP's flags are not locked and the display uses them too.

- `capture_task` (priority 6) reads the microphone at 48 kHz stereo with 30 dB gain in
  8 ms blocks and puts them in a stream buffer (4 readings, in PSRAM). It never analyzes.
  If the buffer is full or a read fails, the block is lost; the count of lost blocks rides
  in the header of the next block. After 25 failed reads in a row it logs one error and ends.
- `audio_task` (priority 5) takes 8 blocks (64 ms) per reading, decimates to 8 kHz, slides
  the window by 512 samples, runs `app_pitch` and logs one line per reading:
  `rms=... clarity=... hz=... ms=...`, where `ms` is the analysis time only. A block that
  reports lost blocks logs a warning and restarts the window, so no window mixes audio from
  before and after a gap. If capture has ended it logs one error and ends.

When either task ends, for a setup failure or the reasons above, it sets a shared stop
flag and the other task ends too: `capture_task` checks it once per block. The stream
buffer is counted as used by both tasks; each task gives up its share after its last
stream call, and the last one deletes the buffer. If `audio_task` cannot be created the
buffer is deleted at once; if `capture_task` cannot be created, `audio_task` is stopped
and deletes it.

Each task logs its stack high-water mark once, after 100 readings. Audio failures end
only the audio tasks; Recovery stays reachable. The screen is `app_tuner`; the
readings are only logged for now and do not reach it yet.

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
