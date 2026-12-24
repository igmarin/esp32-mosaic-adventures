# app_display

Sets up the board's display and optional touch for GSP.

```c
esp_gsp_esp_lcd_config_t display;
esp_err_t err = app_display_init(&display);
/* On ESP_OK, pass &display to esp_gsp_esp_lcd_start with the bundle config. */
```

The panel needs `render_alignment.x_pixels = 4` and `width_pixels = 4`; keep both. After a change,
check text updates on the physical panel: the simulator and Iris screenshots cannot prove
alignment.

Every file but this README matches the tuner's, and `make test` checks it. Its
[README](../../../tuner/components/app_display/README.md) has the full contract: ownership,
timing and errors.
