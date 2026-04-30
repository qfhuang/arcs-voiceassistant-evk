#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>
#include <errno.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "xtts/acomp_xtts.h"
#include "sysutils.h"
#ifdef CONFIG_ACMF
#include "acmf.h"
#else
#include "tunner_audio_play.h"
#endif

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
#include <stdio.h>
#include <sys/stat.h>
#include <dirent.h>
#endif

#define TAG "scan_xtts"
#include "lisa_log.h"

/* XTTS status codes */
#define XTTS_STATUS_PCM_BEGIN   (1UL << 0)
#define XTTS_STATUS_PCM_END     (1UL << 2)
#define XTTS_STATUS_PCM_STOP    (1UL << 3)

/* XTTS default parameters */
#define XTTS_ROLE_LINGXIAOQI    (1)  /* Chinese */
#define XTTS_ROLE_LUCY          (2)  /* English */
#define XTTS_SPEED_DEFAULT      35
#define XTTS_VOLUME_DEFAULT     50

/* Play task configuration */
#define XTTS_PLAY_TASK_STACK_SIZE    4096
#define XTTS_PLAY_TASK_PRIORITY      8
#define XTTS_WRITE_RETRY_DELAY_MS    1U
#define XTTS_WRITE_MAX_RETRIES       2000U

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
#define XTTS_DUMP_DIR "/SD:/tts"
static int g_dump_file_index;
#endif

/* Module state */
static struct {
    SemaphoreHandle_t xtts_done_sem;
    SemaphoreHandle_t xtts_rx_sem;
    TaskHandle_t play_task;
    bool xtts_finished;
    bool xtts_done_notified;
    bool xtts_play_started;
    bool aborted;
#ifdef CONFIG_ACMF
    acmf_handle_t *play_handle;
#endif
} g_scan_xtts;

#define XTTS_AUDIO_RATE  24000U
#define XTTS_AUDIO_CH    1
#define XTTS_AUDIO_BITS  16

/* Forward declarations */
int scan_xtts_init(void);
void scan_xtts_abort(void);
void scan_xtts_cleanup(void);

/* Audio output */

static int xtts_audio_out_init(void)
{
#ifdef CONFIG_ACMF
    acmf_config_t fmt = {
        .sample_rate = XTTS_AUDIO_RATE,
        .channels = XTTS_AUDIO_CH,
        .bits_per_sample = XTTS_AUDIO_BITS,
    };
    g_scan_xtts.play_handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &fmt);
    if (!g_scan_xtts.play_handle) {
        LISA_LOGE(TAG, "acmf_handle_open(dac) failed");
        return -1;
    }

    acmf_hw_config_t hw = {
        .sample_rate = XTTS_AUDIO_RATE,
        .channels = XTTS_AUDIO_CH,
        .bits_per_sample = XTTS_AUDIO_BITS,
    };
    int ret = acmf_handle_set_hw_config(g_scan_xtts.play_handle, &hw);
    if (ret != 0 && ret != -ENOTSUP) {
        LISA_LOGW(TAG, "acmf_handle_set_hw_config %uHz failed: %d (resampling will apply)",
                  XTTS_AUDIO_RATE, ret);
    }
    return 0;
#else
    int ret = tunner_audio_play_init();
    if (ret != 0) {
        return ret;
    }

    return tunner_audio_direct_prepare(XTTS_AUDIO_RATE);
#endif
}

static void xtts_audio_out_stop(void)
{
#ifdef CONFIG_ACMF
    if (g_scan_xtts.play_handle) {
        acmf_handle_close(g_scan_xtts.play_handle);
        g_scan_xtts.play_handle = NULL;
    }
#else
    (void)tunner_audio_play_stop();
#endif
}

static int xtts_audio_out_write(const void *data, uint32_t len)
{
#ifdef CONFIG_ACMF
    if (!g_scan_xtts.play_handle) {
        return -1;
    }
    int samples = (int)(len / sizeof(int16_t));
    if (samples <= 0) {
        return 0;
    }
    int ret = acmf_handle_write(g_scan_xtts.play_handle,
                                (const int16_t *)data, samples);
    if (ret < 0) {
        return ret;
    }
    /* acmf returns samples written; convert back to bytes for the caller. */
    return ret * (int)sizeof(int16_t);
#else
    return tunner_audio_direct_write(data, len, XTTS_AUDIO_RATE);
#endif
}

static int xtts_audio_out_write_all(const uint8_t *data, uint32_t len)
{
    uint32_t total = 0;
    uint32_t retry_count = 0;

    while (total < len) {
        int sent = xtts_audio_out_write(data + total, len - total);

        if (sent > 0) {
            total += (uint32_t)sent;
            retry_count = 0;
            if (!g_scan_xtts.xtts_play_started) {
                g_scan_xtts.xtts_play_started = true;
                LISA_LOGI(TAG, "xtts playback start, first_chunk=%u bytes", total);
            }
            continue;
        }

        if (sent < 0) {
            return -1;
        }

        retry_count++;
        if (retry_count >= XTTS_WRITE_MAX_RETRIES) {
            LISA_LOGW(TAG, "direct tuner write timeout, written=%u requested=%u",
                      total, len);
            return -1;
        }

        vTaskDelay(pdMS_TO_TICKS(XTTS_WRITE_RETRY_DELAY_MS));
    }

    return 0;
}

static void xtts_play_task(void *arg)
{
    (void)arg;

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
    char dump_path[32];
    g_dump_file_index++;
    snprintf(dump_path, sizeof(dump_path), XTTS_DUMP_DIR "/%04d.pcm", g_dump_file_index);

    FILE *dump_fp = fopen(dump_path, "wb");
    if (dump_fp) {
        LISA_LOGI(TAG, "dump file created: %s", dump_path);
    } else {
        LISA_LOGW(TAG, "dump file create failed: %s", dump_path);
    }
#endif

    while (1) {
        uint32_t len;
        uint16_t desc_idx;
        bool rx_drained = true;

        xSemaphoreTake(g_scan_xtts.xtts_rx_sem, pdMS_TO_TICKS(50));

        while (1) {
            uint8_t *buffer = acomp_xtts_stream_rx_buffer_get(0, &len, &desc_idx);
            if ((buffer == NULL) || (len == 0)) {
                break;
            }

            rx_drained = false;
            if (xtts_audio_out_write_all(buffer, len) != 0) {
                LISA_LOGE(TAG, "direct tuner write failed, drop=%u", len);
            }

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
            if (dump_fp) {
                fwrite(buffer, 1, len, dump_fp);
            }
#endif
            acomp_xtts_stream_rx_buffer_release(0, desc_idx, len, buffer);
        }

        if (g_scan_xtts.xtts_finished &&
            rx_drained &&
            !g_scan_xtts.xtts_done_notified) {

#ifndef CONFIG_ACMF
            /* Wait for tuner to flush the tail frame and finish playback. */
            tunner_audio_play_drain(5000);
#endif

            g_scan_xtts.xtts_done_notified = true;
            xSemaphoreGive(g_scan_xtts.xtts_done_sem);
            break;
        }
    }

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
    if (dump_fp) {
        fclose(dump_fp);
        LISA_LOGI(TAG, "dump file saved: %s", dump_path);
    }
#endif

    g_scan_xtts.play_task = NULL;
    vTaskDelete(NULL);
}

/* XTTS event callback */

static void xtts_event_handler(uint32_t event, void *event_data,
                                uint32_t event_data_len, void *priv)
{
    (void)priv;

    if ((event & XTTS_CB_EVENT_STATUS) &&
        event_data && event_data_len >= sizeof(uint32_t)) {
        uint32_t status = *(uint32_t *)event_data;

        if (status == XTTS_STATUS_PCM_BEGIN) {
            LISA_LOGI(TAG, "xtts pcm begin");
        } else if (status == XTTS_STATUS_PCM_END) {
            LISA_LOGI(TAG, "xtts pcm end");
            g_scan_xtts.xtts_finished = true;
        } else if (status == XTTS_STATUS_PCM_STOP) {
            LISA_LOGI(TAG, "xtts pcm stop");
            g_scan_xtts.xtts_finished = true;
        }

        if (g_scan_xtts.xtts_rx_sem) {
            xSemaphoreGive(g_scan_xtts.xtts_rx_sem);
        }
    }

    if (event & XTTS_CB_EVENT_STREAM_UPDATE) {
        if (g_scan_xtts.xtts_rx_sem) {
            xSemaphoreGive(g_scan_xtts.xtts_rx_sem);
        }
    }
}

/* Public API */

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
static void xtts_dump_dir_recreate(void)
{
    static bool is_created = false;
    if (is_created) {        
        return;
    }
    is_created = true;
    DIR *dir = opendir(XTTS_DUMP_DIR);
    if (dir) {
        struct dirent *ent;
        char path[48];
        while ((ent = readdir(dir)) != NULL) {
            snprintf(path, sizeof(path), XTTS_DUMP_DIR "/%s", ent->d_name);
            remove(path);
        }
        closedir(dir);
        remove(XTTS_DUMP_DIR);
    }

    mkdir(XTTS_DUMP_DIR, 0);
    g_dump_file_index = 0;
    LISA_LOGI(TAG, "dump dir recreated: %s", XTTS_DUMP_DIR);
}
#endif

int scan_xtts_init(void)
{
    memset(&g_scan_xtts, 0, sizeof(g_scan_xtts));

    g_scan_xtts.xtts_done_sem = xSemaphoreCreateBinary();
    g_scan_xtts.xtts_rx_sem = xSemaphoreCreateBinary();
    if (!g_scan_xtts.xtts_done_sem || !g_scan_xtts.xtts_rx_sem) {
        LISA_LOGE(TAG, "create semaphore failed");
        return -1;
    }

    int ret = xtts_audio_out_init();
    if (ret != 0) {
        LISA_LOGE(TAG, "audio out init failed: %d", ret);
        return ret;
    }

    ret = acomp_xtts_do_prepare(xtts_event_handler, NULL);
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_xtts_do_prepare failed: %d", ret);
        xtts_audio_out_stop();
        vSemaphoreDelete(g_scan_xtts.xtts_done_sem);
        vSemaphoreDelete(g_scan_xtts.xtts_rx_sem);
        return ret;
    }

    acomp_xtts_set_speed(XTTS_SPEED_DEFAULT);
    acomp_xtts_set_volume(XTTS_VOLUME_DEFAULT);
    /* Role will be set per-synthesis based on detected language */

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
    xtts_dump_dir_recreate();
#endif

    LISA_LOGI(TAG, "scan_xtts_init ok");
    return 0;
}

int scan_xtts_synthesize(const char *text, uint8_t language)
{
    if (!text || strlen(text) == 0) {
        LISA_LOGE(TAG, "invalid text");
        return -1;
    }

    /* Set TTS role based on detected language */
    int role = (language == 0) ? XTTS_ROLE_LINGXIAOQI : XTTS_ROLE_LUCY;
    acomp_xtts_set_role(role);
    LISA_LOGI(TAG, "TTS role set to %s", (language == 0) ? "Chinese" : "English");

    g_scan_xtts.xtts_finished = false;
    g_scan_xtts.xtts_done_notified = false;
    g_scan_xtts.xtts_play_started = false;
    g_scan_xtts.aborted = false;
    xSemaphoreTake(g_scan_xtts.xtts_done_sem, 0);

    /* Create play task to consume PCM data */
    BaseType_t xret = xTaskCreate(
        xtts_play_task,
        "xtts_play",
        XTTS_PLAY_TASK_STACK_SIZE,
        NULL,
        XTTS_PLAY_TASK_PRIORITY,
        &g_scan_xtts.play_task
    );
    if (xret != pdPASS) {
        LISA_LOGE(TAG, "create xtts_play task failed");
        return -1;
    }

    int ret = acomp_xtts_synth_text(text, strlen(text));
    if (ret != 0) {
        LISA_LOGE(TAG, "acomp_xtts_synth_text failed: %d", ret);
        return ret;
    }

    /* Wait for play task to drain all PCM data */
    if (xSemaphoreTake(g_scan_xtts.xtts_done_sem,
                       pdMS_TO_TICKS(60000)) != pdPASS) {
        LISA_LOGE(TAG, "xtts synthesis timeout");
        return -1;
    }

    LISA_LOGI(TAG, "xtts synthesis completed");
    return 0;
}

void scan_xtts_abort(void)
{
    g_scan_xtts.aborted = true;
    g_scan_xtts.xtts_finished = true;
    acomp_xtts_stop();
    if (g_scan_xtts.xtts_rx_sem) {
        xSemaphoreGive(g_scan_xtts.xtts_rx_sem);
    }

    LISA_LOGI(TAG, "xtts aborted");
}

void scan_xtts_cleanup(void)
{
    acomp_xtts_do_cleanup();
    xtts_audio_out_stop();

    if (g_scan_xtts.xtts_done_sem) {
        vSemaphoreDelete(g_scan_xtts.xtts_done_sem);
        g_scan_xtts.xtts_done_sem = NULL;
    }
    if (g_scan_xtts.xtts_rx_sem) {
        vSemaphoreDelete(g_scan_xtts.xtts_rx_sem);
        g_scan_xtts.xtts_rx_sem = NULL;
    }

    LISA_LOGI(TAG, "scan_xtts_cleanup ok");
}
