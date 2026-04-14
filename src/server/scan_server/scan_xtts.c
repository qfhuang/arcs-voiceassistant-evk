#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "xtts/acomp_xtts.h"
#include "lisa_device.h"
#include "lisa_audio.h"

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
#define XTTS_SPEED_DEFAULT      50
#define XTTS_VOLUME_DEFAULT     50

/* Audio output configuration (24KHz 16bit mono, matching XTTS output format) */
#define XTTS_AUDIO_DEVICE_NAME       "audio0"
#define XTTS_AUDIO_BUFFER_COUNT      8
#define XTTS_AUDIO_BUFFER_SAMPLES    256

/* Play task configuration */
#define XTTS_PLAY_TASK_STACK_SIZE    2048
#define XTTS_PLAY_TASK_PRIORITY      8

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
#define XTTS_DUMP_DIR "/SD:/tts"
static int g_dump_file_index;
#endif

/* Module state */
static struct {
    SemaphoreHandle_t xtts_done_sem;
    SemaphoreHandle_t xtts_rx_sem;
    TaskHandle_t play_task;
    lisa_device_t *audio_dev;
    bool xtts_finished;
    bool audio_started;
    bool aborted;
} g_scan_xtts;

/* Forward declarations */
int scan_xtts_init(void);
void scan_xtts_abort(void);
void scan_xtts_cleanup(void);

/* Audio output */

static int xtts_audio_out_init(void)
{
    g_scan_xtts.audio_dev = lisa_device_get(XTTS_AUDIO_DEVICE_NAME);
    if (!g_scan_xtts.audio_dev || !lisa_device_ready(g_scan_xtts.audio_dev)) {
        LISA_LOGE(TAG, "%s device not ready", XTTS_AUDIO_DEVICE_NAME);
        return -1;
    }

    lisa_audio_play_config_t play_config = {
        .format = {
            .sample_rate = LISA_AUDIO_RATE_24K,
            .channels = LISA_AUDIO_CH_LEFT,
            .sample_bits = LISA_AUDIO_BIT_16,
        },
        .gain = {
            .analog_gain = 0,
            .digital_gain = -12,
        },
        .buffer_count = XTTS_AUDIO_BUFFER_COUNT,
        .buffer_samples = XTTS_AUDIO_BUFFER_SAMPLES,
    };

    int ret = lisa_audio_play_config(g_scan_xtts.audio_dev, &play_config);
    if (ret != LISA_DEVICE_OK) {
        LISA_LOGE(TAG, "play config failed: %d", ret);
        return ret;
    }

    ret = lisa_audio_play_start(g_scan_xtts.audio_dev);
    if (ret != LISA_DEVICE_OK) {
        LISA_LOGE(TAG, "play start failed: %d", ret);
        return ret;
    }

    g_scan_xtts.audio_started = true;
    LISA_LOGI(TAG, "audio out init ok");
    return 0;
}

static void xtts_audio_out_stop(void)
{
    if (!g_scan_xtts.audio_dev || !g_scan_xtts.audio_started) {
        return;
    }

    lisa_audio_play_flush(g_scan_xtts.audio_dev);
    lisa_audio_play_stop(g_scan_xtts.audio_dev);
    g_scan_xtts.audio_started = false;
}

/* PCM play task - drains rx buffers and writes to audio device */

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

    while (1 ) {
        uint32_t len;
        uint16_t desc_idx;
        bool drained = true;

        xSemaphoreTake(g_scan_xtts.xtts_rx_sem, pdMS_TO_TICKS(10));


        while (1) {

            if(g_scan_xtts.aborted && g_scan_xtts.xtts_finished){
                break;
            }

            uint8_t *buffer = acomp_xtts_stream_rx_buffer_get(0, &len, &desc_idx);
            if (!buffer || len == 0) {
                break;
            }

            drained = false;
            if (g_scan_xtts.audio_dev && g_scan_xtts.audio_started) {
                
                lisa_audio_play_write(g_scan_xtts.audio_dev, buffer, len / sizeof(int16_t));
            }
#if CONFIG_SCAN_XTTS_DEBUG_DUMP
            if (dump_fp) {
                fwrite(buffer, 1, len, dump_fp);
            }
#endif
            acomp_xtts_stream_rx_buffer_release(0, desc_idx, len, buffer);
        }

        if (g_scan_xtts.xtts_finished && drained ) {

            break;
        }
    }

#if CONFIG_SCAN_XTTS_DEBUG_DUMP
    if (dump_fp) {
        fclose(dump_fp);
        LISA_LOGI(TAG, "dump file saved: %s", dump_path);
    }
#endif

    if (g_scan_xtts.xtts_done_sem) {
        xSemaphoreGive(g_scan_xtts.xtts_done_sem);
    }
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
    g_scan_xtts.aborted = false;
    xSemaphoreTake(g_scan_xtts.xtts_done_sem, 0);

    /* Create play task to consume PCM data */
    BaseType_t xret = xTaskCreate(
        xtts_play_task,
        "xtts_play",
        XTTS_PLAY_TASK_STACK_SIZE / sizeof(StackType_t),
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
    acomp_xtts_stop();
    /* 唤醒播放线程，让它立即检查 aborted 标志 */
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
