// SPDX-License-Identifier: Apache-2.0
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#include "app_display.h"
#include "app_pitch.h"
#include "app_tuner.h"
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

#error "Temporary deliberate build error: proves that CI fails (#11)"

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

/** Audio from capture_task to audio_task. Created by audio_start(); deleted by release_stream(). */
static StreamBufferHandle_t audio_stream;
/**
 * Set by either audio task when it ends, after its last use of audio_stream; the other task then
 * ends too. capture_task sets it after its last send, so audio_task drains what was queued first.
 */
static atomic_bool pipeline_stop;
/** Tasks that may still use audio_stream. The last one to call release_stream() deletes it. */
static atomic_int stream_users;

/**
 * Give up one task's use of audio_stream and delete it when no task uses it any more.
 *
 * Call once per task in stream_users, after that task's last stream call. The other task has
 * either released already or still holds its share, so the stream is never freed in use.
 */
static void release_stream(void)
{
    if (atomic_fetch_sub(&stream_users, 1) == 1) {
        vStreamBufferDeleteWithCaps(audio_stream);
        audio_stream = NULL;
    }
}

/* The composition root retains owned handles, never controller internals. */
static struct {
    esp_gsp_handle_t ui;
    app_tuner_handle_t controller;
} application;

/**
 * The screen controller as seen by audio_task: NULL until app_main has created it.
 *
 * audio_task starts before the UI, so it may run before the controller exists or, if the UI fails,
 * without one. app_main stores the handle once, after app_tuner_create() succeeds; audio_task loads
 * it once per reading. The atomic makes that handoff race free, and the controller lives until
 * reboot, so a loaded handle never dangles.
 */
static _Atomic(app_tuner_handle_t) screen;

/**
 * Read the microphone and push audio blocks into audio_stream. Never analyzes.
 *
 * The stream buffer has one writer, so the free space can only grow between the check and the send:
 * a block is sent whole or not at all. When there is no room, the block is dropped and counted.
 * The count travels in the header of the next block that fits (see audio_block_t). A failed
 * read also counts as a lost block. After READ_MAX_FAILURES failed reads in a row the task ends
 * with one error. Setup failure also ends only this task, so Recovery stays reachable. The task
 * also ends when audio_task has ended (pipeline_stop), checked once per block.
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
    while (!atomic_load(&pipeline_stop)) {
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
        /* Always whole: this task is the only writer and the reader only frees space, so the
         * space checked above is still there. */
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
    atomic_store(&pipeline_stop, true);
    release_stream();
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
        const bool ended = atomic_load(&pipeline_stop);
        const size_t got = xStreamBufferReceive(audio_stream, (uint8_t *)block + have, sizeof *block - have,
                                                pdMS_TO_TICKS(RECEIVE_TIMEOUT_MS));
        have += got;
        /* Nothing more after the end, even with a partial block: drop it rather than wait forever. */
        if (ended && got == 0) {
            return false;
        }
    }
    return true;
}

/**
 * Turn blocks from audio_stream into pitch readings and show each one on the screen.
 *
 * Takes BLOCKS_PER_READING blocks, decimates them to 8 kHz and slides the analysis window by
 * HOP_SAMPLES. Every reading, found or not, goes through a tuner_model_t owned by this task, and
 * the resulting view goes to the screen with app_tuner_show() once app_main has published the
 * controller in `screen`; before that, and when the UI failed, the model still runs but nothing is
 * drawn. Drawing happens later on the render task, so its errors are read with
 * app_tuner_last_error(): each new one is logged once and never stops the task. With
 * CONFIG_TUNER_LOG_READINGS each reading is also logged.
 *
 * A block with a non-zero gap restarts the window: its reading in progress is thrown
 * away, the first complete reading after it only refreshes the decimator filter, and nothing is
 * analyzed until the window again holds APP_PITCH_WINDOW real samples. No window ever mixes audio
 * from before and after a gap. When capture has ended it clears the note from the screen, logs one
 * error and ends. Ending for any reason,
 * setup failure included, sets pipeline_stop so capture_task ends as well.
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
    esp_gsp_err_t logged_err = ESP_GSP_OK; /* Last drawing error logged, so each is logged once. */
    tuner_model_t model;                   /* Owned by this task alone: the model is not thread safe. */
    tuner_model_init(&model);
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
        float hz = 0.0f;
#if CONFIG_TUNER_LOG_READINGS
        const int64_t start = esp_timer_get_time();
#endif
        const bool found = app_pitch_detect(pitch, window, &hz);
#if CONFIG_TUNER_LOG_READINGS
        const int64_t detected_us = esp_timer_get_time();
#endif
        /* Every reading, found or not, so silence clears the note after a few misses. */
        const tuner_view_t view = tuner_model_update(&model, found, hz);
        const app_tuner_handle_t shown_on = atomic_load(&screen);
        if (shown_on != NULL) {
            (void)app_tuner_show(shown_on, &view); /* Fails only for NULL arguments. */
            const esp_gsp_err_t draw_err = app_tuner_last_error(shown_on);
            if (draw_err != logged_err) {
                ESP_LOGE(TAG, "Screen update failed (%d)", (int)draw_err);
                logged_err = draw_err;
            }
        }
#if CONFIG_TUNER_LOG_READINGS
        const int64_t shown_us = esp_timer_get_time();
        float rms = 0.0f, clarity = 0.0f;
        app_pitch_levels(pitch, &rms, &clarity);
        ESP_LOGI(TAG, "rms=%.5f clarity=%.3f hz=%.2f note=%s%d cents=%d ms=%.1f total_ms=%.1f", rms, clarity,
                 found ? hz : 0.0f, view.has_note ? view.note : "-", view.octave, view.cents,
                 (double)(detected_us - start) / 1000.0, (double)(shown_us - start) / 1000.0);
#endif
        if (++readings == STACK_REPORT_READINGS) {
            ESP_LOGI(TAG, "audio stack high-water mark: %u of %u bytes free",
                     (unsigned)uxTaskGetStackHighWaterMark(NULL), AUDIO_STACK_BYTES);
        }
    }
    /* Nothing updates the screen from here on, so do not leave the last note on it. */
    const app_tuner_handle_t last_screen = atomic_load(&screen);
    if (last_screen != NULL) {
        tuner_model_init(&model);
        const tuner_view_t silence = tuner_model_update(&model, false, 0.0f);
        (void)app_tuner_show(last_screen, &silence);
    }
    ESP_LOGE(TAG, "Audio stopped: the microphone capture has ended");

stop:
    app_pitch_destroy(pitch);
    heap_caps_free(block);
    heap_caps_free(stereo);
    heap_caps_free(window);
    atomic_store(&pipeline_stop, true);
    release_stream();
    vTaskDelete(NULL);
}

/**
 * Start the audio pipeline: the stream buffer, audio_task and capture_task.
 *
 * Failures are logged, never fatal. If audio_task cannot start, the stream is deleted at once. If
 * capture_task cannot start, audio_task is told so, ends and deletes the stream.
 */
static void audio_start(void)
{
    audio_stream = xStreamBufferCreateWithCaps(QUEUED_READINGS * BLOCKS_PER_READING * sizeof(audio_block_t), 1,
                                               MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (audio_stream == NULL) {
        ESP_LOGE(TAG, "Audio stream buffer not created; the tuner cannot hear");
        return;
    }
    /* Both shares are counted before either task exists, so neither can delete the stream early. */
    atomic_store(&stream_users, 2);
    if (xTaskCreate(audio_task, "audio", AUDIO_STACK_BYTES, NULL, AUDIO_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Audio task not started; the tuner cannot hear");
        vStreamBufferDeleteWithCaps(audio_stream);
        audio_stream = NULL;
        return;
    }
    if (xTaskCreate(capture_task, "capture", CAPTURE_STACK_BYTES, NULL, CAPTURE_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Capture task not started; the tuner cannot hear");
        atomic_store(&pipeline_stop, true);
        release_stream(); /* capture_task's share. */
    }
}

/**
 * Start the device: Recovery, audio tasks, UI bundle, display, GSP and the controller.
 *
 * Called once by ESP-IDF in task context. Returns after startup. app_main itself does not
 * abort: a failed NVS init is logged and Recovery still starts (NVS is never erased), and
 * a failed UI step is logged and returns early, so Recovery stays reachable. The audio tasks start before
 * the UI so microphone measurements work without a display.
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
    const esp_gsp_err_t tuner_err = app_tuner_create(application.ui, &application.controller);
    if (tuner_err != ESP_GSP_OK) {
        ESP_LOGE(TAG, "Tuner screen not created (%d); Recovery RPC remains active", (int)tuner_err);
        return;
    }
    /* GSP retains the callback context. Device UI/controller live until reboot;
     * teardown requires quiescing GSP before app_tuner_destroy(), then closing UI. */
    /* From the next reading on, audio_task sends its views to the screen. */
    atomic_store(&screen, application.controller);
    ESP_LOGI(TAG, "Tuner screen ready");
}
