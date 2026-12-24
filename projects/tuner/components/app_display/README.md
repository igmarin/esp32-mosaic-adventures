# app_display

Sets up the board's display and optional touch for GSP (RGB565, byte order, rotation, TE and
render alignment).

```c
esp_gsp_esp_lcd_config_t display;
esp_err_t err = app_display_init(&display);
/* On ESP_OK, pass &display to esp_gsp_esp_lcd_start with the bundle config. */
```

## Keep the 4-pixel alignment

The CO5300 panel needs each refresh window's X origin and width in multiples of 4 pixels. So
`app_display_init()` sets `render_alignment.x_pixels = 4` and `width_pixels = 4`. Keep both: GSP
does not expand windows by default, and the BSP's rounder only covers LVGL.

After changing display setup, check partial refresh on the physical panel while the note, cents
and marker update. Look for shifted pixels, corruption and stale regions. The simulator and Iris
screenshots cannot prove panel alignment: Iris captures the pixels before the panel transfer.

## Contract

- Call once at boot, before GSP starts. Not from an ISR, and not concurrently.
- The configuration is written only on success.
- The hardware handles belong to the BSP and live until reboot. Do not free them or
  reinitialize the BSP while GSP uses them.
- If touch fails, the result is still `ESP_OK`, with `display.touch == NULL`.
- Errors: `ESP_ERR_INVALID_ARG` for a NULL output, `ESP_ERR_INVALID_STATE` for a missing panel
  or IO, otherwise the BSP's error.
- It may block for driver timeouts, with no other deadline. A partial setup is not rolled back.
  Keep Recovery running if the UI cannot start.
