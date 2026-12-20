// SPDX-License-Identifier: Apache-2.0
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "app_display.h"
#include "app_hello.h"
#include "app_pitch.h"
#include "bsp/esp_mosaico.h"
#include "esp_heap_caps.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "iris_ota_support.h"
#include "iris_screen_mirror.h"
#include "nvs_flash.h"
#include "ui_bundle.h"

static const char *TAG = "tuner";

/** Stereo frames per capture block: 8 ms at 48 kHz, short enough to keep up with the I2S queue (20-30 ms). */
#define BLOCK_FRAMES 384
/** Blocks in one reading. 8 * 384 = 3072 frames (64 ms), a multiple of 6 as the decimator needs. */
#define BLOCKS_PER_READING 8
/** Stereo frames in one reading. */
#define READ_FRAMES (BLOCK_FRAMES * BLOCKS_PER_READING)
/** Samples at 8 kHz that one reading adds to the window (READ_FRAMES / 6). */
#define HOP_SAMPLES (READ_FRAMES / 6)
/** Readings the stream buffer can hold: the slack that lets analysis be slower than capture for a moment. */
#define QUEUED_READINGS 4
/** Microphone gain in dB. Tune from the measured levels. */
#define MIC_GAIN_DB 30.0f
/** Wait after a failed read, in ms, so a broken microphone cannot flood the log. */
#define READ_RETRY_MS 200
/** Consecutive failed reads (about 5 s) after which capture gives up. */
#define READ_MAX_FAILURES 25
/** Wait in audio_task for data, in ms, before it checks whether capture has ended. */
#define RECEIVE_TIMEOUT_MS 1000
/** Readings after which each task logs its stack high-water mark once. */
#define STACK_REPORT_READINGS 100
/** Capture stack in bytes: small locals, the buffer is on the heap. */
#define CAPTURE_STACK_BYTES 4096
/** Audio stack in bytes: small locals, but logging floats needs room. */
#define AUDIO_STACK_BYTES 6144
/** Capture must preempt analysis, or the I2S queue overflows while analysis runs. */
#define CAPTURE_PRIORITY 6
/** Analysis runs below capture and above the idle task; the UI is not time critical. */
#define AUDIO_PRIORITY 5

/**
 * One capture block as it travels through the stream buffer.
 *
 * `gap` is in-band: it rides in the same bytes as the audio, so the stream buffer keeps it in order
 * with the audio and no second channel can race with it.
 */
typedef struct {
    uint32_t gap;                      /**< Blocks lost just before this one (dropped or failed reads). */
    int16_t samples[BLOCK_FRAMES * 2]; /**< Interleaved left/right samples at 48 kHz. */
} audio_block_t;

/** Bytes of one reading, as the decimator input. */
#define READ_BYTES (BLOCKS_PER_READING * sizeof(((audio_block_t *)0)->samples))

/** Audio from capture_task to audio_task. Created in app_main and kept until reboot. */
static StreamBufferHandle_t audio_stream;
/** Set by capture_task when it ends, after its last send. Read by audio_task. */
static atomic_bool capture_ended;

/* The composition root retains owned handles, never controller internals. */
static struct {
    esp_gsp_handle_t ui;
    app_hello_handle_t controller;
} application;

/**
 * Read the microphone and push audio blocks into audio_stream. Never analyzes.
 *
 * The stream buffer has one writer, so the free space can only grow between the check and the send:
 * a block is sent whole or not at all. When there is no room, the block is dropped and counted.
 * The count travels in the header of the next block that fits (see audio_block_t). A failed
 * read also counts as a lost block. After READ_MAX_FAILURES failed reads in a row the task ends
 * with one error. Setup failure also ends only this task, so Recovery stays reachable.
 *
 * @param arg Unused.
 */
static void capture_task(void *arg)
{
    (void)arg;
    audio_block_t *block = heap_caps_malloc(sizeof *block, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    esp_codec_dev_handle_t mic = bsp_audio_codec_microphone_init();
    bool opened = false;
    if (block == NULL || mic == NULL) {
        ESP_LOGE(TAG, "Capture setup failed (block=%p mic=%p)", (void *)block, (void *)mic);
        goto stop;
    }

    esp_codec_dev_sample_info_t format = {
        .sample_rate = BSP_AUDIO_DEFAULT_SAMPLE_RATE,
        .bits_per_sample = BSP_AUDIO_DEFAULT_BITS_PER_SAMPLE,
        .channel = BSP_AUDIO_DEFAULT_CHANNELS,
        .channel_mask = 0,
    };
    int ret = esp_codec_dev_open(mic, &format);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Microphone open failed (codec error %d)", ret);
        goto stop;
    }
    opened = true;
    ret = esp_codec_dev_set_in_gain(mic, MIC_GAIN_DB);
    if (ret != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "Microphone gain failed (codec error %d)", ret);
        goto stop;
    }

    uint32_t gap = 0;  /* Blocks lost since the last block sent. */
    int failures = 0;  /* Failed reads in a row. */
    uint32_t sent = 0; /* Blocks sent, for the one-time stack report. */
    while (true) {
        ret = esp_codec_dev_read(mic, block->samples, sizeof block->samples);
        if (ret != ESP_CODEC_DEV_OK) {
            gap++;
            if (++failures >= READ_MAX_FAILURES) {
                ESP_LOGE(TAG, "Microphone read failed %d times in a row (codec error %d); the tuner cannot hear",
                         failures, ret);
                goto stop;
            }
            ESP_LOGE(TAG, "Microphone read failed (codec error %d)", ret);
            vTaskDelay(pdMS_TO_TICKS(READ_RETRY_MS));
            continue;
        }
        failures = 0;
        if (xStreamBufferSpacesAvailable(audio_stream) < sizeof *block) {
            gap++; /* Drop the whole block; never part of one. */
            continue;
        }
        block->gap = gap;
        gap = 0;
        xStreamBufferSend(audio_stream, block, sizeof *block, 0);
        if (++sent == STACK_REPORT_READINGS * BLOCKS_PER_READING) {
            ESP_LOGI(TAG, "capture stack high-water mark: %u of %u bytes free",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL), CAPTURE_STACK_BYTES);
        }
    }

stop:
    if (opened) {
        esp_codec_dev_close(mic);
    }
    heap_caps_free(block);
    atomic_store(&capture_ended, true);
    vTaskDelete(NULL);
}

/**
 * Take one whole block from audio_stream, handling partial receives.
 *
 * @param block Receives the block. Owned by the caller.
 * @return true on success; false when capture has ended and no more data will come.
 */
static bool receive_block(audio_block_t *block)
{
    size_t have = 0;
    while (have < sizeof *block) {
        /* Read the flag before receiving: if it was set, everything capture sent is already queued. */
        const bool ended = atomic_load(&capture_ended);
        have += xStreamBufferReceive(audio_stream, (uint8_t *)block + have, sizeof *block - have,
                                     pdMS_TO_TICKS(RECEIVE_TIMEOUT_MS));
        if (ended && have == 0) {
            return false;
        }
    }
    return true;
}

/**
 * Turn blocks from audio_stream into pitch readings and log one line per reading.
 *
 * Takes BLOCKS_PER_READING blocks, decimates them to 8 kHz and slides the analysis window by
 * HOP_SAMPLES. A block with a non-zero gap restarts the window: its reading in progress is thrown
 * away, the first complete reading after it only refreshes the decimator filter, and nothing is
 * logged until the window again holds APP_PITCH_WINDOW real samples. No window ever mixes audio
 * from before and after a gap. Ends with one error when capture has ended.
 *
 * @param arg Unused.
 */
static void audio_task(void *arg)
{
    (void)arg;
    app_pitch_t *pitch = app_pitch_create();
    audio_block_t *block = heap_caps_malloc(sizeof *block, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    int16_t *stereo = heap_caps_malloc(READ_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    float *window = heap_caps_malloc(APP_PITCH_WINDOW * sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (pitch == NULL || block == NULL || stereo == NULL || window == NULL) {
        ESP_LOGE(TAG, "Audio setup failed (pitch=%p block=%p buffer=%p window=%p)", (void *)pitch, (void *)block,
                 (void *)stereo, (void *)window);
        goto stop;
    }
    memset(window, 0, APP_PITCH_WINDOW * sizeof(float));

    size_t filled = 0; /* Real samples in the window, up to APP_PITCH_WINDOW. */
    size_t blocks = 0; /* Blocks collected for the current reading. */
    bool skip = false; /* The next complete reading only warms up the decimator after a gap. */
    unsigned readings = 0;
    while (receive_block(block)) {
        if (block->gap != 0) {
            ESP_LOGW(TAG, "Audio gap: %u block(s) lost; window restarted", (unsigned)block->gap);
            filled = 0;
            blocks = 0;
            skip = true;
        }
        memcpy(stereo + blocks * BLOCK_FRAMES * 2, block->samples, sizeof block->samples);
        if (++blocks < BLOCKS_PER_READING) {
            continue;
        }
        blocks = 0;
        memmove(window, window + HOP_SAMPLES, (APP_PITCH_WINDOW - HOP_SAMPLES) * sizeof(float));
        app_pitch_decimate(pitch, stereo, READ_FRAMES, window + APP_PITCH_WINDOW - HOP_SAMPLES);
        if (skip) {
            skip = false;
            continue;
        }
        if (filled < APP_PITCH_WINDOW) {
            filled += HOP_SAMPLES;
            if (filled < APP_PITCH_WINDOW) {
                continue;
            }
        }
        float hz = 0.0f, rms = 0.0f, clarity = 0.0f;
        const int64_t start = esp_timer_get_time();
        const bool found = app_pitch_detect(pitch, window, &hz);
        const int64_t elapsed_us = esp_timer_get_time() - start;
        app_pitch_levels(pitch, &rms, &clarity);
        ESP_LOGI(TAG, "rms=%.5f clarity=%.3f hz=%.2f ms=%.1f", rms, clarity, found ? hz : 0.0f,
                 (double)elapsed_us / 1000.0);
        if (++readings == STACK_REPORT_READINGS) {
            ESP_LOGI(TAG, "audio stack high-water mark: %u of %u bytes free",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL), AUDIO_STACK_BYTES);
        }
    }
    ESP_LOGE(TAG, "Audio stopped: the microphone capture has ended");

stop:
    app_pitch_destroy(pitch);
    heap_caps_free(block);
    heap_caps_free(stereo);
    heap_caps_free(window);
    vTaskDelete(NULL);
}

/**
 * Start the audio pipeline: the stream buffer, audio_task and capture_task.
 *
 * Failures are logged, never fatal. If capture_task cannot start, audio_task is told so and ends.
 */
static void audio_start(void)
{
    audio_stream = xStreamBufferCreateWithCaps(QUEUED_READINGS * BLOCKS_PER_READING * sizeof(audio_block_t), 1,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (audio_stream == NULL) {
        ESP_LOGE(TAG, "Audio stream buffer not created; the tuner cannot hear");
        return;
    }
    if (xTaskCreate(audio_task, "audio", AUDIO_STACK_BYTES, NULL, AUDIO_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Audio task not started; the tuner cannot hear");
        return;
    }
    if (xTaskCreate(capture_task, "capture", CAPTURE_STACK_BYTES, NULL, CAPTURE_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Capture task not started; the tuner cannot hear");
        atomic_store(&capture_ended, true);
    }
}

/**
 * Start the device: Recovery, audio tasks, UI bundle, display, GSP and the controller.
 *
 * Called once by ESP-IDF in task context. Returns after startup; if the bundle
 * or display fails, it returns early and Recovery stays reachable. The audio
 * tasks start before the UI so microphone measurements work without a display.
 * Other errors abort through ESP_ERROR_CHECK.
 */
void app_main(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_boot_probe());
    ESP_ERROR_CHECK(nvs_flash_init());
    /* Recovery must remain reachable even when the UI bundle cannot be loaded. */
    iris_ota_support_start();
    /* These BSP calls use unlocked flags. Both the microphone and the display need them, from two
     * tasks, so run them once here before any task exists. Failure is logged; each user reports its own error. */
    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "Shared I2C bus not initialized");
    }
    if (bsp_power_set_vcc_3v3(true) != ESP_OK) {
        ESP_LOGE(TAG, "VCC_3V3 rail not enabled");
    }
    audio_start();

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
    ESP_ERROR_CHECK(iris_screen_mirror_init());
    ESP_ERROR_CHECK(esp_gsp_esp_lcd_start(&config, &display, &application.ui));
    ESP_ERROR_CHECK(iris_screen_mirror_attach(application.ui));
    ESP_ERROR_CHECK(app_hello_create(application.ui, &application.controller));
    /* GSP retains the callback context. Device UI/controller live until reboot;
     * teardown requires quiescing GSP before app_hello_destroy(), then closing UI. */
    ESP_LOGI(TAG, "GSP Hello World ready");
}
