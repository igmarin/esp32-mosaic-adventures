# app_wake

The Wake the Mac screen. For now it shows the name of the app and one status line; the
connection, state and pause button come with
[#31](https://github.com/igmarin/esp32-mosaic-adventures/issues/31).

- `wake_screen.c`: plain C texts of the screen, tested in `../../tests/`.
- `app_wake.c`: draws them with the bindings generated from `ui/main.json`.
- `ui/main.json`: the scene, with its fonts and their license in `ui/fonts/`. CMake generates
  the bundle; generated bindings stay in the build.
- `host/`: desktop adapter and its separate CMake build, excluded from the ESP32 build. It
  prints `wake_mac_backend: last_error=...` every 5 s.

The only public dependency is ESP-GSP. It never imports display, BSP or `main`.

```c
esp_gsp_err_t err = app_wake_start(ui);
```

Call once from the task that started GSP (Host: before polling). It keeps no state, borrows
`ui` only during the call, creates no task or timer, and returns
`ESP_GSP_ERR_INVALID_ARG` for NULL or the error of the GSP setter. A character that is not in
the label's `font_charset` is not drawn.
