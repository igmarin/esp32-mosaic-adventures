# Wake the Mac: main

Starts Recovery, the UI bundle, the display, GSP, the screen and then the motion sensor. It holds
no drawing or input rules. The sensor's readings
[do not reach the screen yet](../README.md#what-exists-today), and there is no Bluetooth.

| Failure | Result |
|---|---|
| NVS | Logged; Recovery still starts. NVS is never erased |
| Bundle, display, screen mirror, GSP or screen start | Logged; `app_main()` returns. Recovery stays reachable and the sensor is not started |
| Sensor start | Logged; the screen stays up |
| Recovery start (`iris_ota_support_start()`) | This shared code uses `ESP_ERROR_CHECK`: it aborts and the board reboots |

`app_main()` itself never aborts.
