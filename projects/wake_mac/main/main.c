// SPDX-License-Identifier: Apache-2.0
#include "app_display.h"
#include "app_presence.h"
#include "app_wake.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "iris_ota_support.h"
#include "iris_screen_mirror.h"
#include "nvs_flash.h"
#include "ui_bundle.h"

static const char *TAG = "wake_mac";

/* The composition root retains owned handles, never controller internals. */
static struct {
    esp_gsp_handle_t ui;
} application;

/**
 * Start the device: Recovery, UI bundle, display, GSP, the screen and the motion sensor.
 *
 * Called once by ESP-IDF in task context. Returns after startup. app_main() itself never aborts:
 * a failed NVS init is logged and Recovery still starts (NVS is never erased), and a failed UI
 * step is logged and returns early, so Recovery stays reachable. iris_ota_support_start() does
 * abort if Recovery support cannot start.
 */
void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    const esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err != ESP_OK) {
        ESP_LOGE(TAG, "NVS not initialized (0x%x); Recovery starts without it", nvs_err);
    }
    /* Recovery must remain reachable even when the UI bundle cannot be loaded. */
    iris_ota_support_start();

    esp_gsp_config_t config;
    const esp_err_t err = ui_bundle_open(&config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GSP UI unavailable (0x%x); Recovery RPC remains active", err);
        return;
    }
    esp_gsp_esp_lcd_config_t display;
    const esp_err_t display_err = app_display_init(&display);
    if (display_err != ESP_OK) {
        ESP_LOGE(TAG, "Display unavailable (0x%x); Recovery RPC remains active", display_err);
        return;
    }
    const esp_err_t mirror_err = iris_screen_mirror_init();
    if (mirror_err != ESP_OK) {
        ESP_LOGE(TAG, "Screen mirror unavailable (0x%x); Recovery RPC remains active", mirror_err);
        return;
    }
    const esp_err_t start_err = esp_gsp_esp_lcd_start(&config, &display, &application.ui);
    if (start_err != ESP_OK) {
        ESP_LOGE(TAG, "GSP not started (0x%x); Recovery RPC remains active", start_err);
        return;
    }
    const esp_err_t attach_err = iris_screen_mirror_attach(application.ui);
    if (attach_err != ESP_OK) {
        ESP_LOGE(TAG, "Screen mirror not attached (0x%x); Recovery RPC remains active", attach_err);
        return;
    }
    /* The sensor's readings and Bluetooth do not reach the screen yet: it starts as not paired with no sensor. */
    const esp_gsp_err_t screen_err = app_wake_start(application.ui, NULL, NULL);
    if (screen_err != ESP_GSP_OK) {
        ESP_LOGE(TAG, "Screen not drawn (%d); Recovery RPC remains active", (int)screen_err);
        return;
    }
    /* The device UI lives until reboot. */
    ESP_LOGI(TAG, "Wake the Mac screen ready");

    /* After the screen: the sensor and the display share a power rail that the BSP does not lock. */
    const app_presence_config_t presence = APP_PRESENCE_CONFIG_DEFAULT();
    const esp_err_t presence_err = app_presence_start(&presence);
    if (presence_err != ESP_OK) {
        ESP_LOGE(TAG, "Motion sensor not read (0x%x); Recovery RPC remains active", presence_err);
    }
}
