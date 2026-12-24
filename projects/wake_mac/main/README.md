# main: device composition root

Initializes platform services, starts Recovery, loads the UI bundle, prepares the display,
starts GSP, starts the screen and starts the motion sensor, in that order. It contains no input
handling or drawing rules and exports no headers. The sensor's readings do not reach the screen
yet and there is no Bluetooth, so it gives the screen no status and no pair callback: the screen
shows "Not paired" and "No sensor".

Private dependencies: `app_display`, `app_presence`, `app_wake`, Iris, Recovery, bundle loading,
screen mirroring, NVS and logging. Shared product/platform components retain their names. Central
dependency pins/overrides live in `idf_component.yml`.

ESP-IDF invokes `app_main()` once in task context; it takes no parameters and returns after
startup. Its private composition context retains only owned opaque handles; the UI lives until
reboot.

No startup error aborts or reboots. A failed `nvs_flash_init()` is logged and Recovery still
starts (NVS is never erased). A failure of the bundle, display, screen mirror, GSP start or
`app_wake_start()` is logged and `app_main()` returns, leaving Recovery reachable. A failure of
`app_presence_start()` is logged and the screen stays up.
Build/run the project through the workspace launcher described in the root README.
