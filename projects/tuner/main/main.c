// SPDX-License-Identifier: Apache-2.0
#include <stdatomic.h>
#include <stdint.h>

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
#include "motor_mute.h"
#include "nvs_flash.h"
#include "ui_bundle.h"
#include "window_assembler.h"

static const char *TAG = "tuner";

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
/** Silent views audio_task sends after capture ends: about a second of retries at one per reading. */
#define CLEAR_CALLS 16
/** Time between them, in ms: the time of one reading. */
#define CLEAR_PERIOD_MS 64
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

/** Stops the motor at the end of a buzz. NULL when there are no buzzes; set before the audio tasks start. */
static esp_timer_handle_t motor_off_timer;
/** True from just before the motor is switched on until motor_off() has switched it off. */
static atomic_bool motor_running;
/**
 * The motor_mute deadline in esp_timer µs, 0 before the first buzz. capture_task drops the blocks
 * whose read ends before it, and every block while motor_running is set. Written by audio_task and
 * then by motor_off(), never both at once: audio_task starts no buzz while motor_running is set.
 */
static _Atomic int64_t mute_until_us;

/**
 * Switch the motor off. Runs in the esp_timer task, MOTOR_MUTE_PULSE_US after buzz(); buzz() also
 * calls it from audio_task when the start fails, with no timer armed.
 *
 * A stop that fails is logged and tried again one pulse later; while the retries run the microphone
 * stays muted and no other buzz starts. If a retry cannot be scheduled, capture resumes and the next
 * buzz may start, although the motor may still be running.
 *
 * @param arg Unused.
 */
static void motor_off(void *arg)
{
    (void)arg;
    const esp_err_t err = bsp_motor_set(false);
    /* The tail counts from the real stop, however late the timer runs. */
    atomic_store(&mute_until_us, motor_mute_after_off(esp_timer_get_time()));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Motor not stopped (0x%x)", err);
        if (esp_timer_start_once(motor_off_timer, MOTOR_MUTE_PULSE_US) == ESP_OK) {
            return; /* motor_running stays set, so capture stays muted until the next attempt. */
        }
    }
    atomic_store(&motor_running, false);
}

/**
 * Vibrate once, without waiting: a one-shot timer switches the motor off.
 *
 * The microphone deadline is published before the motor starts, so no block that hears it is kept.
 * Does nothing without a motor or while a buzz is running. A failure is logged and switches the
 * motor off with motor_off(). Call only from audio_task.
 */
static void buzz(void)
{
    if (motor_off_timer == NULL || atomic_load(&motor_running)) {
        return;
    }
    atomic_store(&motor_running, true);
    atomic_store(&mute_until_us, motor_mute_after_on(esp_timer_get_time()));
    esp_err_t err = bsp_motor_set(true);
    if (err == ESP_OK) {
        err = esp_timer_start_once(motor_off_timer, MOTOR_MUTE_PULSE_US);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Buzz failed (0x%x)", err);
        /* Never leave it on without a timer to stop it. It may have run, so this mutes the tail. */
        motor_off(NULL);
        return;
    }
    ESP_LOGI(TAG, "In tune: buzz");
}

/**
 * Prepare the vibration motor and its stop timer.
 *
 * Call once, before the audio tasks start. A failure is logged and leaves the tuner without
 * buzzes: bsp_motor_set() is then never called, since it would retry the setup on every call.
 */
static void motor_start(void)
{
    esp_err_t err = bsp_motor_init();
    if (err == ESP_OK) {
        const esp_timer_create_args_t timer = {.callback = motor_off, .name = "motor_off"};
        err = esp_timer_create(&timer, &motor_off_timer);
    }
    if (err != ESP_OK) {
        motor_off_timer = NULL;
        ESP_LOGE(TAG, "Vibration unavailable (0x%x)", err);
    }
}

/**
 * Read the microphone and push audio blocks into audio_stream. Never analyzes.
 *
 * The stream buffer has one writer, so the free space can only grow between the check and the send:
 * a block is sent whole or not at all. When there is no room, the block is dropped and counted.
 * Blocks read while motor_running is set, or whose read ends before mute_until_us, may hold motor
 * noise: they are read, so the I2S queue drains, and dropped, counted as muted too. The counts
 * travel in the header of the next block that is sent (see window_block_t). A failed
 * read also counts as a lost block. After READ_MAX_FAILURES failed reads in a row the task ends
 * with one error. Setup failure also ends only this task, so Recovery stays reachable. The task
 * also ends when audio_task has ended (pipeline_stop), checked once per block.
 *
 * @param arg Unused.
 */
static void capture_task(void *arg)
{
    (void)arg;
    window_block_t *block = heap_caps_malloc(sizeof *block, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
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

    uint32_t gap = 0;   /* Blocks lost or muted since the last block sent. */
    uint32_t muted = 0; /* The muted ones among them. */
    int failures = 0;   /* Failed reads in a row. */
    uint32_t sent = 0;  /* Blocks sent, for the one-time stack report. */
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
        /* The flag first: once it reads false, the deadline set by motor_off() is visible. It covers
         * a stop timer that runs later than the deadline set before the pulse. */
        if (atomic_load(&motor_running) || motor_mute_drops(atomic_load(&mute_until_us), esp_timer_get_time())) {
            gap++;
            muted++;
            continue;
        }
        if (xStreamBufferSpacesAvailable(audio_stream) < sizeof *block) {
            gap++; /* Drop the whole block; never part of one. */
            continue;
        }
        block->gap = gap;
        block->muted = muted;
        gap = 0;
        muted = 0;
        /* Always whole: this task is the only writer and the reader only frees space, so the
         * space checked above is still there. */
        xStreamBufferSend(audio_stream, block, sizeof *block, 0);
        if (++sent == STACK_REPORT_READINGS * WINDOW_READING_BLOCKS) {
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
 * Turn blocks from audio_stream into pitch readings and show each one on the screen.
 *
 * The bytes received go to a window_assembler_t, which builds the analysis window. Every reading,
 * found or not, goes through a tuner_model_t owned by this task, and
 * the resulting view goes to the screen with app_tuner_show() once app_main has published the
 * controller in `screen`; before that, and when the UI failed, the model still runs but nothing is
 * drawn. Drawing happens later on the render task, so its errors are read with
 * app_tuner_last_error(): each new one is logged once and never stops the task. With
 * CONFIG_TUNER_LOG_READINGS each reading is also logged. A view with `vibrate` set calls buzz(),
 * with or without a screen.
 *
 * A block with a non-zero gap restarts the window (see window_assembler.h); it is logged, as a
 * warning only when some of its blocks were lost rather than muted for the motor, and the
 * model is not updated until a window is ready again. When capture has ended it clears the note
 * from the screen, logs one error and ends. Ending for any reason,
 * setup failure included, sets pipeline_stop so capture_task ends as well.
 *
 * @param arg Unused.
 */
static void audio_task(void *arg)
{
    (void)arg;
    app_pitch_t *pitch = app_pitch_create();
    window_assembler_t *assembler = heap_caps_malloc(sizeof *assembler, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (pitch == NULL || assembler == NULL) {
        ESP_LOGE(TAG, "Audio setup failed (pitch=%p assembler=%p)", (void *)pitch, (void *)assembler);
        goto stop;
    }
    window_assembler_init(assembler, pitch);

    unsigned readings = 0;
    esp_gsp_err_t logged_err = ESP_GSP_OK; /* Last drawing error logged, so each is logged once. */
    tuner_model_t model;                   /* Owned by this task alone: the model is not thread safe. */
    tuner_model_init(&model);
    for (;;) {
        /* Read the flag before receiving: if it was set, everything capture sent is already queued. */
        const bool ended = atomic_load(&pipeline_stop);
        size_t space = 0;
        void *into = window_assembler_input(assembler, &space);
        const size_t got = xStreamBufferReceive(audio_stream, into, space, pdMS_TO_TICKS(RECEIVE_TIMEOUT_MS));
        /* Nothing more after the end, even with a partial block: drop it rather than wait forever. */
        if (ended && got == 0) {
            break;
        }
        const window_step_t step = window_assembler_commit(assembler, got);
        if (step.gap > step.muted) {
            ESP_LOGW(TAG, "Audio gap: %u block(s) lost; window restarted", (unsigned)(step.gap - step.muted));
        }
        if (step.muted != 0) {
            ESP_LOGI(TAG, "Motor noise: %u block(s) left out; window restarted", (unsigned)step.muted);
        }
        if (step.window == NULL) {
            continue;
        }
        float hz = 0.0f;
#if CONFIG_TUNER_LOG_READINGS
        const int64_t start = esp_timer_get_time();
#endif
        const bool found = app_pitch_detect(pitch, step.window, &hz);
#if CONFIG_TUNER_LOG_READINGS
        const int64_t detected_us = esp_timer_get_time();
#endif
        /* Every reading, found or not, so silence clears the note after a few misses. */
        const tuner_view_t view = tuner_model_update(&model, found, hz);
        if (view.vibrate) {
            buzz();
        }
        const app_tuner_handle_t shown_on = atomic_load(&screen);
        if (shown_on != NULL) {
            (void)app_tuner_show(shown_on, &view); /* A failure is in app_tuner_last_error(), logged below. */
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
        /* Repeated as the readings were: a later call retries what failed and deletes the draw timer. */
        for (int i = 0; i < CLEAR_CALLS; i++) {
            (void)app_tuner_show(last_screen, &silence);
            vTaskDelay(pdMS_TO_TICKS(CLEAR_PERIOD_MS));
        }
        const esp_gsp_err_t draw_err = app_tuner_last_error(last_screen);
        if (draw_err != logged_err) {
            ESP_LOGE(TAG, "Screen update failed (%d)", (int)draw_err);
        }
    }
    ESP_LOGE(TAG, "Audio stopped: the microphone capture has ended");

stop:
    app_pitch_destroy(pitch);
    heap_caps_free(assembler);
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
    /* One byte more than the blocks: this call creates the buffer statically, and FreeRTOS
     * keeps one byte of static storage unused. */
    audio_stream = xStreamBufferCreateWithCaps(QUEUED_READINGS * WINDOW_READING_BLOCKS * sizeof(window_block_t) + 1, 1,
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
 * Start the device: Recovery, motor, audio tasks, UI bundle, display, GSP and the controller.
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
    motor_start();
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
