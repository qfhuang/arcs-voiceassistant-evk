/**
 * @file mic_test.c
 * @brief Shell command for MIC self-play-and-record test
 *
 * Usage: mic_test [rec_again] [rec_dgain] [play_again] [play_dgain] [mic_type]
 */
#include "shell.h"
#include "MICChecker.h"
#include "lisa_audio.h"
#include "lisa_device.h"
#include "lisa_thread.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"

#include "sysutils.h"

#define TAG "mic_test"
#include "lisa_log.h"

#define MIC_TEST_FREQ         1000
#define MIC_TEST_SAMPLE_RATE  16000
#define MIC_TEST_DURATION_MS  3000
#define MIC_TEST_FRAME_SIZE   256
#define MIC_TEST_BUF_COUNT    16
#define MIC_TEST_WARMUP_MS    200
#define MIC_TEST_TICK_MS      16
#define MIC_TEST_GAIN_MIN     (-20)
#define MIC_TEST_GAIN_MAX     40

typedef struct {
    int16_t data[MIC_TEST_FRAME_SIZE];
    uint32_t samples;
} mic_test_buffer_t;

__psram_bss__ static MICChecker_handle_t g_mt_checker_mem[2];
static MICChecker_handle_t *g_mt_checker[2] = {NULL, NULL};
static int g_mt_checker_count = 0;
static QueueHandle_t g_mt_queue = NULL;
static TaskHandle_t g_mt_task = NULL;

static void mic_test_process_task(void *param)
{
    mic_test_buffer_t buffer;
    int16_t mic1_buf[MIC_TEST_FRAME_SIZE];
    int16_t mic2_buf[MIC_TEST_FRAME_SIZE];

    while (xQueueReceive(g_mt_queue, &buffer, portMAX_DELAY) == pdTRUE) {
        if (g_mt_checker_count == 1) {
            MICChecker_write(g_mt_checker[0], buffer.data,
                             (int)(buffer.samples * sizeof(int16_t)));
        } else if (g_mt_checker_count == 2) {
            int half = buffer.samples / 2;
            for (int i = 0; i < half; i++) {
                mic1_buf[i] = buffer.data[i * 2];
                mic2_buf[i] = buffer.data[i * 2 + 1];
            }
            MICChecker_write(g_mt_checker[0], mic1_buf,
                             (int)(half * sizeof(int16_t)));
            MICChecker_write(g_mt_checker[1], mic2_buf,
                             (int)(half * sizeof(int16_t)));
        }
    }
}

static void mic_test_audio_callback(const lisa_audio_event_t *event, void *user_data)
{
    BaseType_t woken = pdFALSE;

    if (!g_mt_queue || !event->record_buffer || event->record_samples == 0) {
        return;
    }

    mic_test_buffer_t buffer;
    buffer.samples = event->record_samples > MIC_TEST_FRAME_SIZE
                         ? MIC_TEST_FRAME_SIZE
                         : event->record_samples;
    memcpy(buffer.data, event->record_buffer, buffer.samples * sizeof(int16_t));
    xQueueSendFromISR(g_mt_queue, &buffer, &woken);
    portYIELD_FROM_ISR(woken);
}

static void generate_sine_wave(int16_t *buf, int samples, int freq, int sample_rate)
{
    const double TWO_PI = 2.0 * 3.14159265358979323846;
    double phase_inc = TWO_PI * freq / sample_rate;

    for (int i = 0; i < samples; i++) {
        buf[i] = (int16_t)(20000.0 * sin(phase_inc * i));
    }
}
static int shell_mic_test(int argc, char **argv)
{
    Shell *shell = shellGetCurrent();
    int ret = -1;

    int8_t rec_again = 12, rec_dgain = 0, play_again = 0, play_dgain = 0;
    int mic_type = 1;

    if (argc >= 2) rec_again = (int8_t)atoi(argv[1]);
    if (argc >= 3) rec_dgain = (int8_t)atoi(argv[2]);
    if (argc >= 4) play_again = (int8_t)atoi(argv[3]);
    if (argc >= 5) play_dgain = (int8_t)atoi(argv[4]);
    if (argc >= 6) mic_type = atoi(argv[5]);

    if (rec_again < MIC_TEST_GAIN_MIN || rec_again > MIC_TEST_GAIN_MAX ||
        rec_dgain < MIC_TEST_GAIN_MIN || rec_dgain > MIC_TEST_GAIN_MAX ||
        play_again < MIC_TEST_GAIN_MIN || play_again > MIC_TEST_GAIN_MAX ||
        play_dgain < MIC_TEST_GAIN_MIN || play_dgain > MIC_TEST_GAIN_MAX) {
        shellPrint(shell, "Error: gain range %d~%ddB\r\n", MIC_TEST_GAIN_MIN, MIC_TEST_GAIN_MAX);
        return -1;
    }
    if (mic_type != 1 && mic_type != 2) {
        shellPrint(shell, "Error: mic_type must be 1(single) or 2(dual)\r\n");
        return -1;
    }

    shellPrint(shell, "MIC test: rec_again=%d rec_dgain=%d play_again=%d play_dgain=%d mic_type=%d\r\n",
               rec_again, rec_dgain, play_again, play_dgain, mic_type);

    lisa_device_t *audio_dev = lisa_device_get("audio0");
    if (!audio_dev) {
        shellPrint(shell, "Error: audio device not found\r\n");
        return -1;
    }

    g_mt_queue = xQueueCreate(MIC_TEST_BUF_COUNT, sizeof(mic_test_buffer_t));
    if (!g_mt_queue) {
        shellPrint(shell, "Error: queue create failed\r\n");
        return -1;
    }

    /* 初始化 MICChecker */
    g_mt_checker_count = mic_type;
    MICChecker_cfg_t cfg = {.channels = 1, .sample_bits = 16, .sample_rate = MIC_TEST_SAMPLE_RATE};

    for (int i = 0; i < g_mt_checker_count; i++) {
        g_mt_checker[i] = MICChecker_create(&g_mt_checker_mem[i], &cfg);
        if (!g_mt_checker[i]) {
            shellPrint(shell, "Error: MICChecker init failed\r\n");
            goto cleanup;
        }
    }

    /* 创建处理任务 */
    if (xTaskCreate(mic_test_process_task, "mic_test", 4096, NULL, 7, &g_mt_task) != pdPASS) {
        shellPrint(shell, "Error: task create failed\r\n");
        goto cleanup;
    }

    /* 配置音频 */
    lisa_audio_channel_t rec_ch = (mic_type == 1) ? LISA_AUDIO_CH_LEFT : LISA_AUDIO_CH_STEREO;
    lisa_audio_record_config_t rec_cfg = {
        .format = {LISA_AUDIO_RATE_16K, rec_ch, LISA_AUDIO_BIT_16},
        .gain = {rec_again, rec_dgain},
        .differential_input = true,
        .enable_hpf = true,
    };
    lisa_audio_record_config(audio_dev, &rec_cfg);

    lisa_audio_play_config_t play_cfg = {
        .format = {LISA_AUDIO_RATE_16K, LISA_AUDIO_CH_LEFT, LISA_AUDIO_BIT_16},
        .gain = {play_again, play_dgain},
        .buffer_count = 16,
        .buffer_samples = MIC_TEST_FRAME_SIZE,
    };
    lisa_audio_play_config(audio_dev, &play_cfg);

    /* 生成正弦波 */
    int16_t play_buf[MIC_TEST_FRAME_SIZE];
    generate_sine_wave(play_buf, MIC_TEST_FRAME_SIZE, MIC_TEST_FREQ, MIC_TEST_SAMPLE_RATE);

    /* 注册回调并开始播放 */
    lisa_audio_register_callback(audio_dev, mic_test_audio_callback, NULL);
    lisa_audio_play_start(audio_dev);

    /* 预热阶段 */
    int elapsed_ms = 0;
    while (elapsed_ms < MIC_TEST_WARMUP_MS) {
        lisa_audio_play_write(audio_dev, play_buf, MIC_TEST_FRAME_SIZE);
        lisa_thread_mdelay(MIC_TEST_TICK_MS);
        elapsed_ms += MIC_TEST_TICK_MS;
    }

    /* 启动录音 */
    lisa_audio_record_start(audio_dev);
    shellPrint(shell, "Recording started...\r\n");

    /* 播放+录音 */
    while (elapsed_ms < MIC_TEST_DURATION_MS) {
        lisa_audio_play_write(audio_dev, play_buf, MIC_TEST_FRAME_SIZE);
        lisa_thread_mdelay(MIC_TEST_TICK_MS);
        elapsed_ms += MIC_TEST_TICK_MS;
    }
    lisa_audio_play_flush(audio_dev);

    /* 停止音频 */
    lisa_audio_play_stop(audio_dev);
    lisa_audio_record_stop(audio_dev);
    lisa_audio_unregister_callback(audio_dev, mic_test_audio_callback);

    /* 等待队列排空 */
    lisa_thread_mdelay(100);

    /* 获取结果 */
    int final_result = 0;
    for (int i = 0; i < g_mt_checker_count; i++) {
        int result = MICChecker_get_result(g_mt_checker[i]);
        shellPrint(shell, "MIC[%d] result: 0x%X\r\n%s",
                   i, result, g_mt_checker[i]->checker.m_pResult);
        final_result |= result;
    }

    if (g_mt_checker_count >= 2) {
        int cross = MICChecker_cross_check(g_mt_checker, g_mt_checker_count);
        shellPrint(shell, "Cross check: 0x%X\r\n", cross);
        final_result |= cross;
    }

    shellPrint(shell, "\r\nResult: %s\r\n", final_result == 0 ? "PASS" : "FAIL");
    ret = 0;

cleanup:
    if (g_mt_task) {
        vTaskDelete(g_mt_task);
        g_mt_task = NULL;
    }
    if (g_mt_queue) {
        vQueueDelete(g_mt_queue);
        g_mt_queue = NULL;
    }
    for (int i = 0; i < g_mt_checker_count; i++) {
        if (g_mt_checker[i]) {
            MICChecker_clean(g_mt_checker[i]);
            g_mt_checker[i] = NULL;
        }
    }
    g_mt_checker_count = 0;

    return ret;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 mic_test, shell_mic_test,
                 "MIC self-play-record test [rec_again] [rec_dgain] [play_again] [play_dgain] [mic_type]");
