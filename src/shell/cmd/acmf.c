#include "stdint.h"
#include "stdio.h"
#include "stdlib.h"
#include "string.h"
#include <errno.h>
#include <math.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"
#include "shell.h"
#include "acmf.h"
#include "acmf_bt.h"
#include "lisa_device.h"
#include "lisa_audio.h"
#include "lisa_mem.h"
#include "lisa_thread.h"

#if CONFIG_APP_PLAYER
#include "pa_manager.h"
#endif

#ifdef CONFIG_FILE_SYSTEM
#include <fcntl.h>
#include <unistd.h>
#endif

#include "acmf_bt.h"
#include "bt_manager.h"
#include "bt_audio_interface_virtual.h"

#define TAG "shell-acmf"
#include "lisa_log.h"

extern bt_audio_error_t bt_vintf_set_encode_mode(bool encode_pcm);

/* Default format for shell commands */
#define SHELL_FMT_RATE 16000
#define SHELL_FMT_CH   1
#define SHELL_FMT_BITS 16
#define DUPLEX_FMT_RATE 8000
#define DUPLEX_FMT_CH   1
#define DUPLEX_FMT_BITS 16
#define DUPLEX_HFP_CVSD_RATE 8000
#define DUPLEX_HFP_MSBC_RATE 16000
#define DUPLEX_FRAME_NUM 15
#define DUPLEX_FRAME_DEN 2000
#define DUPLEX_SPEAKER_BUFFER_MS 16
#define DUPLEX_SPEAKER_QUEUE_DEPTH 20
#define DUPLEX_SPEAKER_MSG_SAMPLES 256
#define DUPLEX_SPEAKER_BLOCK_MAX_SAMPLES 512
#define DUPLEX_SPEAKER_TASK_STACK_SIZE 4096
#define DUPLEX_SPEAKER_TASK_PRIORITY 8
#define DIRECT_BT_TONE_FREQ_HZ 1000
#define DIRECT_BT_A2DP_FRAME_MS 10
#define DIRECT_BT_HFP_FRAME_NUM 15
#define DIRECT_BT_HFP_FRAME_DEN 2000
#define DIRECT_BT_OPEN_TIMEOUT_MS 5000
#define DIRECT_BT_WAIT_POLL_MS 20
#define DIRECT_BT_TASK_STACK_SIZE 4096
#if CONFIG_APP_PLAYER
#ifndef CONFIG_APP_PLAYER_PA_OFF_DELAY_MS
#define CONFIG_APP_PLAYER_PA_OFF_DELAY_MS 1000
#endif
#endif

static const acmf_config_t s_shell_fmt = {
    .sample_rate = SHELL_FMT_RATE,
    .channels = SHELL_FMT_CH,
    .bits_per_sample = SHELL_FMT_BITS,
};

/* 1KHz sine wave LUT at 16kHz sample rate (one period = 16 samples)
 * Amplitude: ~0.9 * 32767 ≈ 29491 to avoid clipping */
static const int16_t s_sine_1khz[16] = {
    0, 11585, 21063, 27246, 29491, 27246, 21063, 11585,
    0, -11585, -21063, -27246, -29491, -27246, -21063, -11585,
};

/* ======== Capture state for rec/loopback ======== */
static struct {
    int16_t *buf;          /* NULL for rec-only (stats only), allocated for loopback */
    int buf_capacity;      /* max samples */
    volatile int buf_count; /* samples recorded so far */
    volatile bool active;
} s_rec;

static struct {
    volatile int mic_samples;
    volatile int played_samples;
    volatile int dropped_samples;
    volatile int speaker_write_fail;
    volatile bool active;
    volatile bool callback_busy;
    volatile bool speaker_stop;
    QueueHandle_t speaker_queue;
    TaskHandle_t speaker_task;
    lisa_device_t *speaker_dev;
    uint16_t speaker_buffer_samples;
} s_duplex;

typedef struct {
    uint16_t samples;
    int16_t data[DUPLEX_SPEAKER_MSG_SAMPLES];
} duplex_speaker_msg_t;

typedef enum {
    DIRECT_BT_MODE_NONE = 0,
    DIRECT_BT_MODE_A2DP,
    DIRECT_BT_MODE_HFP,
} direct_bt_mode_t;

static struct {
    TaskHandle_t task_handle;
    volatile bool running;
    volatile bool task_done;
    volatile bool callback_busy;
    volatile bool open_complete;
    volatile bool open_failed;
    volatile int task_ret;
    int duration_sec;
    direct_bt_mode_t mode;
    bt_audio_format_t format;
    lisa_device_t *speaker_dev;
    bool speaker_started;
    bool speaker_pa_on;
    int speaker_write_fail;
    volatile int downlink_samples;
    volatile int uplink_frames;
} s_direct_bt;

static lisa_audio_rate_t convert_sample_rate(uint32_t rate)
{
    switch (rate) {
        case 8000:
            return LISA_AUDIO_RATE_8K;
        case 16000:
            return LISA_AUDIO_RATE_16K;
        case 24000:
            return LISA_AUDIO_RATE_24K;
        case 32000:
            return LISA_AUDIO_RATE_32K;
        case 48000:
            return LISA_AUDIO_RATE_48K;
        case 96000:
            return LISA_AUDIO_RATE_96K;
        default:
            return LISA_AUDIO_RATE_48K;
    }
}

static lisa_audio_channel_t convert_channels(uint8_t channels)
{
    switch (channels) {
        case 1:
            return LISA_AUDIO_CH_LEFT;
        case 2:
            return LISA_AUDIO_CH_STEREO;
        default:
            return LISA_AUDIO_CH_STEREO;
    }
}

static lisa_audio_bits_t convert_bits(uint8_t bits)
{
    switch (bits) {
        case 16:
            return LISA_AUDIO_BIT_16;
        case 24:
            return LISA_AUDIO_BIT_24;
        case 32:
            return LISA_AUDIO_BIT_32;
        default:
            return LISA_AUDIO_BIT_16;
    }
}

static int parse_duration_arg(int argc, char **argv, int default_sec, int max_sec)
{
    int duration = default_sec;

    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > max_sec) {
            printf("Invalid duration, using %ds\n", default_sec);
            duration = default_sec;
        }
    }

    return duration;
}

static void direct_bt_reset_state(void)
{
    memset(&s_direct_bt, 0, sizeof(s_direct_bt));
}

#if CONFIG_APP_PLAYER
static int shell_acmf_pa_on(void)
{
    return pa_manager_control(1, 0);
}

static int shell_acmf_pa_off(void)
{
    return pa_manager_control(0, CONFIG_APP_PLAYER_PA_OFF_DELAY_MS);
}

static int shell_acmf_pa_on_for_output(acmf_handle_t *handle, bool *pa_owned)
{
    const char *card_name;

    if (pa_owned) {
        *pa_owned = false;
    }

    card_name = acmf_handle_get_card_name(handle);
    if (!card_name || strcmp(card_name, "dac") != 0) {
        return 0;
    }

    int ret = shell_acmf_pa_on();
    if (ret == 0 && pa_owned) {
        *pa_owned = true;
    }
    return ret;
}

static void shell_acmf_pa_off_if_owned(bool *pa_owned)
{
    if (!pa_owned || !*pa_owned) {
        return;
    }

    int ret = shell_acmf_pa_off();
    if (ret != 0) {
        printf("Speaker PA off failed: %d\n", ret);
    }
    *pa_owned = false;
}
#endif

static void direct_bt_fill_tone(int16_t *buffer, int frames,
                                uint32_t sample_rate, uint8_t channels, float *phase)
{
    const float amplitude = 29491.0f;
    const float phase_step = (2.0f * 3.14159265358979323846f * DIRECT_BT_TONE_FREQ_HZ) /
                             (float)sample_rate;
    const float phase_wrap = 2.0f * 3.14159265358979323846f;

    for (int i = 0; i < frames; i++) {
        int16_t sample = (int16_t)(amplitude * sinf(*phase));

        for (uint8_t ch = 0; ch < channels; ch++) {
            buffer[i * channels + ch] = sample;
        }

        *phase += phase_step;
        if (*phase >= phase_wrap) {
            *phase -= phase_wrap;
        }
    }
}

static void direct_bt_hfp_capture_cb(const void *data, size_t len, void *user_data)
{
    (void)user_data;

    if (!s_direct_bt.speaker_started || !s_direct_bt.speaker_dev || !data || len == 0) {
        return;
    }

    s_direct_bt.callback_busy = true;

    int samples = (int)(len / sizeof(int16_t));
    int ret = lisa_audio_play_write(s_direct_bt.speaker_dev, data, (uint32_t)samples);
    if (ret > 0) {
        s_direct_bt.downlink_samples += ret;
    } else if (ret < 0 && s_direct_bt.speaker_write_fail == 0) {
        s_direct_bt.speaker_write_fail = ret;
        printf("Direct HFP speaker write failed: %d\n", ret);
    }

    s_direct_bt.callback_busy = false;
}

static void direct_bt_audio_task(void *arg)
{
    direct_bt_mode_t mode = (direct_bt_mode_t)(uintptr_t)arg;
    uint32_t sample_rate = s_direct_bt.format.sample_rate;
    uint8_t channels = s_direct_bt.format.channels;
    uint8_t bits_per_sample = s_direct_bt.format.bits_per_sample;
    int duration_sec = s_direct_bt.duration_sec;
    uint32_t total_frames = sample_rate * (uint32_t)duration_sec;
    uint32_t sent_frames = 0;
    uint32_t frame_samples = 0;
    uint32_t bytes_per_frame = 0;
    size_t frame_bytes = 0;
    uint8_t *pcm = NULL;
    float phase = 0.0f;

    if (sample_rate == 0 || channels == 0 || bits_per_sample != 16U) {
        printf("Direct BT unsupported format: %uHz/%uch/%ubit\n",
               (unsigned int)sample_rate, channels, bits_per_sample);
        s_direct_bt.task_ret = -1;
        s_direct_bt.task_done = true;
        s_direct_bt.running = false;
        s_direct_bt.task_handle = NULL;
        vTaskDelete(NULL);
        return;
    }

    if (mode == DIRECT_BT_MODE_HFP) {
        frame_samples = (sample_rate * DIRECT_BT_HFP_FRAME_NUM) / DIRECT_BT_HFP_FRAME_DEN;
    } else {
        frame_samples = sample_rate * DIRECT_BT_A2DP_FRAME_MS / 1000U;
    }
    if (frame_samples == 0) {
        frame_samples = 1;
    }

    bytes_per_frame = channels * (uint32_t)(bits_per_sample / 8U);
    frame_bytes = (size_t)frame_samples * bytes_per_frame;
    pcm = lisa_mem_alloc(frame_bytes);
    if (!pcm) {
        printf("Direct BT alloc failed: %u bytes\n",
               (unsigned int)frame_bytes);
        s_direct_bt.task_ret = -1;
        s_direct_bt.task_done = true;
        s_direct_bt.running = false;
        s_direct_bt.task_handle = NULL;
        vTaskDelete(NULL);
        return;
    }

    s_direct_bt.running = true;
    s_direct_bt.task_ret = 0;

    while (s_direct_bt.running && sent_frames < total_frames) {
        uint32_t frames = total_frames - sent_frames;
        size_t write_bytes = 0;

        if (frames > frame_samples) {
            frames = frame_samples;
        }

        write_bytes = (size_t)frames * bytes_per_frame;
        direct_bt_fill_tone((int16_t *)pcm, (int)frames, sample_rate, channels, &phase);

        int ret = vintf_playback_write(pcm, write_bytes);
        if (ret < 0) {
            printf("Direct BT write failed: %d\n", ret);
            s_direct_bt.task_ret = ret;
            break;
        }

        sent_frames += frames;
    }

    s_direct_bt.uplink_frames = (int)sent_frames;
    s_direct_bt.running = false;
    s_direct_bt.task_done = true;
    s_direct_bt.task_handle = NULL;

    lisa_mem_free(pcm);
    vTaskDelete(NULL);
}

static void direct_bt_open_complete_handler(bt_audio_format_t format)
{
    s_direct_bt.format = format;
    s_direct_bt.open_complete = true;

    if (s_direct_bt.mode == DIRECT_BT_MODE_HFP) {
        lisa_audio_play_config_t play_config = {
            .format = {
                .sample_rate = convert_sample_rate(format.sample_rate),
                .channels = convert_channels(format.channels),
                .sample_bits = convert_bits(format.bits_per_sample),
            },
            .gain = {
                .analog_gain = -10,
                .digital_gain = -10,
            },
            .buffer_count = 3,
            .buffer_samples = (uint16_t)(format.sample_rate * 16 / 1000),
        };

        s_direct_bt.speaker_dev = lisa_device_get("audio0");
        if (!s_direct_bt.speaker_dev) {
            printf("Direct HFP failed to get audio0\n");
            s_direct_bt.open_failed = true;
            return;
        }

        int ret = lisa_audio_play_config(s_direct_bt.speaker_dev, &play_config);
        if (ret != 0) {
            printf("Direct HFP speaker config failed: %d\n", ret);
            s_direct_bt.open_failed = true;
            return;
        }

        ret = lisa_audio_play_start(s_direct_bt.speaker_dev);
        if (ret != 0) {
            printf("Direct HFP speaker start failed: %d\n", ret);
            s_direct_bt.open_failed = true;
            return;
        }

#if CONFIG_APP_PLAYER
        ret = shell_acmf_pa_on();
        if (ret != 0) {
            printf("Direct HFP speaker PA on failed: %d\n", ret);
            lisa_audio_play_stop(s_direct_bt.speaker_dev);
            s_direct_bt.open_failed = true;
            return;
        }
        s_direct_bt.speaker_pa_on = true;
#endif

        s_direct_bt.speaker_started = true;
    }

    if (xTaskCreate(direct_bt_audio_task,
                    (s_direct_bt.mode == DIRECT_BT_MODE_HFP) ? "hfp_vintf" : "a2dp_vintf",
                    DIRECT_BT_TASK_STACK_SIZE,
                    (void *)(uintptr_t)s_direct_bt.mode,
                    8,
                    &s_direct_bt.task_handle) != pdPASS) {
        printf("Direct BT create task failed\n");
        s_direct_bt.open_failed = true;
    }
}

static int direct_bt_wait_open(void)
{
    int waited_ms = 0;

    while (!s_direct_bt.open_complete && !s_direct_bt.open_failed &&
           waited_ms < DIRECT_BT_OPEN_TIMEOUT_MS) {
        lisa_thread_mdelay(DIRECT_BT_WAIT_POLL_MS);
        waited_ms += DIRECT_BT_WAIT_POLL_MS;
    }

    if (s_direct_bt.open_failed) {
        return -1;
    }

    if (!s_direct_bt.open_complete) {
        printf("Direct BT open timeout\n");
        return -1;
    }

    return 0;
}

static void direct_bt_cleanup(void)
{
    s_direct_bt.running = false;

    if (s_direct_bt.task_handle) {
        int timeout = 0;
        while (s_direct_bt.task_handle && timeout++ < 250) {
            lisa_thread_mdelay(DIRECT_BT_WAIT_POLL_MS);
        }
    }

    (void)vintf_profile_close();

    for (int i = 0; i < 100 && s_direct_bt.callback_busy; i++) {
        lisa_thread_mdelay(1);
    }

    if (s_direct_bt.speaker_started && s_direct_bt.speaker_dev) {
        lisa_audio_play_stop(s_direct_bt.speaker_dev);
    }

#if CONFIG_APP_PLAYER
    if (s_direct_bt.speaker_pa_on) {
        int pa_ret = shell_acmf_pa_off();
        if (pa_ret != 0) {
            printf("Direct HFP speaker PA off failed: %d\n", pa_ret);
        }
    }
#endif

    s_direct_bt.speaker_dev = NULL;
    s_direct_bt.speaker_started = false;
    s_direct_bt.speaker_pa_on = false;
}

static int direct_bt_run(direct_bt_mode_t mode, int duration_sec)
{
    vintf_open_info_t info;
    bt_audio_error_t err;

    if (!bt_manager_is_connected()) {
        printf("Bluetooth is not connected\n");
        return -1;
    }

    if (s_direct_bt.task_handle || s_direct_bt.running) {
        printf("Direct BT test is busy\n");
        return -1;
    }

    direct_bt_reset_state();
    s_direct_bt.mode = mode;
    s_direct_bt.duration_sec = duration_sec;

    memset(&info, 0, sizeof(info));
    info.type = (mode == DIRECT_BT_MODE_A2DP) ? VINTF_PROFILE_PLAYBACK : VINTF_PROFILE_CAPTURE;
    info.open_complete_callback = direct_bt_open_complete_handler;
    info.audio_data_callback = (mode == DIRECT_BT_MODE_HFP) ? direct_bt_hfp_capture_cb : NULL;

    if (mode == DIRECT_BT_MODE_A2DP) {
        err = bt_vintf_set_encode_mode(true);
        if (err != BT_AUDIO_OK) {
            printf("Direct BT set encode mode failed: %d\n", err);
            direct_bt_reset_state();
            return -1;
        }
    }

    err = vintf_profile_open(&info);
    if (err != BT_AUDIO_OK) {
        printf("Direct BT open failed: %d\n", err);
        direct_bt_reset_state();
        return -1;
    }

    if (direct_bt_wait_open() != 0) {
        direct_bt_cleanup();
        direct_bt_reset_state();
        return -1;
    }

    while (!s_direct_bt.task_done) {
        lisa_thread_mdelay(DIRECT_BT_WAIT_POLL_MS);
    }

    direct_bt_cleanup();

    printf("Direct %s done: uplink_frames=%d, downlink_samples=%d, ret=%d\n",
           (mode == DIRECT_BT_MODE_A2DP) ? "A2DP" : "HFP",
           s_direct_bt.uplink_frames,
           s_direct_bt.downlink_samples,
           s_direct_bt.task_ret);

    err = s_direct_bt.task_ret;
    direct_bt_reset_state();
    return (err < 0) ? -1 : 0;
}

static void rec_capture_cb(const acmf_capture_event_t *event, void *user_data)
{
    (void)user_data;
    if (!s_rec.active || !event->mic_data || event->mic_samples <= 0) {
        return;
    }

    int avail = s_rec.buf_capacity - s_rec.buf_count;
    int to_copy = event->mic_samples;
    if (to_copy > avail) {
        to_copy = avail;
    }
    if (to_copy <= 0) {
        s_rec.active = false;
        return;
    }

    if (s_rec.buf) {
        memcpy(&s_rec.buf[s_rec.buf_count], event->mic_data,
               to_copy * sizeof(int16_t));
    }
    s_rec.buf_count += to_copy;
}

static uint16_t duplex_speaker_buffer_samples(uint32_t sample_rate)
{
    uint32_t samples = (sample_rate * DUPLEX_SPEAKER_BUFFER_MS) / 1000U;

    if (samples == 0U) {
        samples = 1U;
    } else if (samples > DUPLEX_SPEAKER_BLOCK_MAX_SAMPLES) {
        samples = DUPLEX_SPEAKER_BLOCK_MAX_SAMPLES;
    }

    return (uint16_t)samples;
}

static int duplex_frame_samples(uint32_t sample_rate)
{
    uint32_t samples = (sample_rate * DUPLEX_FRAME_NUM) / DUPLEX_FRAME_DEN;

    if (samples == 0U) {
        samples = 1U;
    } else if (samples > 512U) {
        samples = 512U;
    }

    return (int)samples;
}

static BaseType_t duplex_queue_send(QueueHandle_t queue, const void *item)
{
    if (xPortIsInsideInterrupt()) {
        BaseType_t woken = pdFALSE;
        BaseType_t ret = xQueueSendFromISR(queue, item, &woken);
        if (woken) {
            portYIELD_FROM_ISR(woken);
        }
        return ret;
    }

    return xQueueSend(queue, item, 0);
}

static int duplex_speaker_write_block(const int16_t *samples, int sample_count)
{
    int ret;

    if (!samples || sample_count <= 0 || !s_duplex.speaker_dev) {
        return -EINVAL;
    }

    ret = lisa_audio_play_write(s_duplex.speaker_dev, samples, (uint32_t)sample_count);
    if (ret > 0) {
        s_duplex.played_samples += ret;
        if (ret != sample_count && s_duplex.speaker_write_fail == 0) {
            s_duplex.speaker_write_fail = -EIO;
        }
    } else if (ret < 0 && s_duplex.speaker_write_fail == 0) {
        s_duplex.speaker_write_fail = ret;
    }

    return ret;
}

static void duplex_speaker_task(void *arg)
{
    (void)arg;

    QueueHandle_t queue = s_duplex.speaker_queue;
    int16_t block[DUPLEX_SPEAKER_BLOCK_MAX_SAMPLES];
    int block_samples = 0;
    int target_samples = s_duplex.speaker_buffer_samples;

    if (queue == NULL) {
        s_duplex.speaker_task = NULL;
        vTaskDelete(NULL);
        return;
    }

    if (target_samples <= 0 || target_samples > DUPLEX_SPEAKER_BLOCK_MAX_SAMPLES) {
        target_samples = duplex_speaker_buffer_samples(DUPLEX_FMT_RATE);
    }

    while (!s_duplex.speaker_stop ||
           uxQueueMessagesWaiting(queue) > 0) {
        duplex_speaker_msg_t msg;

        if (xQueueReceive(queue, &msg, pdMS_TO_TICKS(20)) != pdTRUE) {
            continue;
        }

        if (msg.samples == 0) {
            continue;
        }

        int copied = 0;
        while (copied < msg.samples) {
            int copy = target_samples - block_samples;
            if (copy > (int)msg.samples - copied) {
                copy = (int)msg.samples - copied;
            }

            memcpy(&block[block_samples], &msg.data[copied],
                   (size_t)copy * sizeof(int16_t));
            block_samples += copy;
            copied += copy;

            if (block_samples >= target_samples) {
                duplex_speaker_write_block(block, block_samples);
                block_samples = 0;
            }
        }
    }

    if (block_samples > 0) {
        duplex_speaker_write_block(block, block_samples);
    }

    s_duplex.speaker_task = NULL;
    vTaskDelete(NULL);
}

static void duplex_capture_cb(const acmf_capture_event_t *event, void *user_data)
{
    (void)user_data;
    if (!s_duplex.active || !event->mic_data || event->mic_samples <= 0) {
        return;
    }

    s_duplex.callback_busy = true;
    s_duplex.mic_samples += event->mic_samples;

    if (s_duplex.speaker_queue) {
        const int16_t *src = event->mic_data;
        int offset = 0;

        while (offset < event->mic_samples) {
            duplex_speaker_msg_t msg = {0};
            int samples = event->mic_samples - offset;

            if (samples > DUPLEX_SPEAKER_MSG_SAMPLES) {
                samples = DUPLEX_SPEAKER_MSG_SAMPLES;
            }

            msg.samples = (uint16_t)samples;
            memcpy(msg.data, &src[offset], (size_t)samples * sizeof(int16_t));

            if (duplex_queue_send(s_duplex.speaker_queue, &msg) != pdTRUE) {
                s_duplex.dropped_samples += event->mic_samples - offset;
                break;
            }

            offset += samples;
        }
    }
    s_duplex.callback_busy = false;
}

/* ======== acmf_rec [duration_sec] ======== */
static int acmf_rec_handler(int argc, char **argv)
{
    int duration = 5;
    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 30) {
            printf("Invalid duration, using 5s\n");
            duration = 5;
        }
    }

    int total_samples = SHELL_FMT_RATE * duration;

    acmf_handle_t *handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_INPUT, &s_shell_fmt);
    if (!handle) {
        printf("Failed to open input handle\n");
        return -1;
    }

    s_rec.buf = NULL;
    s_rec.buf_capacity = total_samples;
    s_rec.buf_count = 0;
    s_rec.active = true;

    int ret = acmf_handle_capture_register(handle, rec_capture_cb, NULL);
    if (ret != 0) {
        printf("Capture register failed: %d\n", ret);
        acmf_handle_close(handle);
        return -1;
    }

    printf("Recording %ds @ %uHz/%uch...\n", duration,
           SHELL_FMT_RATE, SHELL_FMT_CH);

    for (int i = 0; i < duration * 100 && s_rec.active; i++) {
        lisa_thread_mdelay(10);
    }

    acmf_handle_capture_unregister(handle);
    acmf_handle_close(handle);
    s_rec.active = false;

    printf("Recorded %d samples (%.1fs)\n", s_rec.buf_count,
           (float)s_rec.buf_count / SHELL_FMT_RATE);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_rec, acmf_rec_handler, record audio [duration_sec]);

/* ======== acmf_play [duration_sec] ======== */
static int acmf_play_handler(int argc, char **argv)
{
    int duration = 5;
    int ret = 0;
    bool pa_owned = false;

    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 30) {
            printf("Invalid duration, using 5s\n");
            duration = 5;
        }
    }
    acmf_bt_set_profile(ACMF_BT_PROFILE_A2DP);
    acmf_handle_t *handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &s_shell_fmt);
    if (!handle) {
        printf("Failed to open output handle\n");
        return -1;
    }

#if CONFIG_APP_PLAYER
    ret = shell_acmf_pa_on_for_output(handle, &pa_owned);
    if (ret != 0) {
        printf("Speaker PA on failed: %d\n", ret);
        acmf_handle_close(handle);
        return -1;
    }
#endif

    int total_samples = SHELL_FMT_RATE * duration;
    int lut_len = sizeof(s_sine_1khz) / sizeof(s_sine_1khz[0]);

    printf("Playing 1KHz tone %ds @ %uHz/%uch...\n", duration,
           SHELL_FMT_RATE, SHELL_FMT_CH);

    int16_t chunk[512];
    int written = 0;
    int phase = 0;

    while (written < total_samples) {
        int n = total_samples - written;
        if (n > 512) {
            n = 512;
        }
        for (int i = 0; i < n; i++) {
            chunk[i] = s_sine_1khz[phase % lut_len];
            phase++;
        }
        ret = acmf_handle_write(handle, chunk, n);
        if (ret < 0) {
            printf("Write failed: %d\n", ret);
            break;
        }
        written += n;
    }

    acmf_handle_close(handle);
#if CONFIG_APP_PLAYER
    shell_acmf_pa_off_if_owned(&pa_owned);
#endif
    printf("Played %d samples\n", written);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_play, acmf_play_handler, play 1KHz tone [duration_sec]);

/* ======== acmf_play_file <filepath> [rate] [channels] [count] ========
 * count: total play times. Default 1 (play once). -1 = infinite. */
#ifdef CONFIG_FILE_SYSTEM
static int acmf_play_file_handler(int argc, char **argv)
{
    if (argc < 2) {
        printf("Usage: acmf_play_file <path> [rate] [channels] [count]\n");
        printf("  count: total play times (default 1), -1=infinite\n");
        return -1;
    }

    acmf_config_t fmt = s_shell_fmt;
    if (argc >= 3) {
        fmt.sample_rate = (uint32_t)atoi(argv[2]);
    }
    if (argc >= 4) {
        fmt.channels = (uint8_t)atoi(argv[3]);
    }
    int count = (argc >= 5) ? atoi(argv[4]) : 1;

    const char *filepath = argv[1];
    int fd = open(filepath, O_RDONLY);
    if (fd < 0) {
        printf("Failed to open file: %s\n", filepath);
        return -1;
    }

    acmf_handle_t *handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &fmt);
    if (!handle) {
        printf("Failed to open output handle\n");
        close(fd);
        return -1;
    }

    printf("Playing PCM %s @ %uHz/%uch/%ubit (count=%d)...\n", filepath,
           fmt.sample_rate, fmt.channels, fmt.bits_per_sample, count);

    int16_t chunk[512];
    int bytes_per_sample = fmt.channels * (fmt.bits_per_sample / 8);
    int total_written = 0;
    int iteration = 0;
    bool aborted = false;
    bool pa_owned = false;

#if CONFIG_APP_PLAYER
    int pa_ret = shell_acmf_pa_on_for_output(handle, &pa_owned);
    if (pa_ret != 0) {
        printf("Speaker PA on failed: %d\n", pa_ret);
        acmf_handle_close(handle);
        close(fd);
        return -1;
    }
#endif

    while (count < 0 || iteration < count) {
        while (1) {
            ssize_t n = read(fd, chunk, sizeof(chunk));
            if (n <= 0) {
                break;
            }

            int samples = (int)(n / bytes_per_sample);
            if (samples <= 0) {
                break;
            }

            int ret = acmf_handle_write(handle, chunk, samples);
            if (ret < 0) {
                printf("Write failed: %d\n", ret);
                aborted = true;
                break;
            }
            total_written += ret;
        }

        if (aborted) {
            break;
        }

        iteration++;
        if (count >= 0 && iteration >= count) {
            break;
        }

        if (lseek(fd, 0, SEEK_SET) < 0) {
            printf("Failed to rewind file\n");
            break;
        }
    }

    acmf_handle_close(handle);
#if CONFIG_APP_PLAYER
    shell_acmf_pa_off_if_owned(&pa_owned);
#endif
    close(fd);
    printf("Played %d samples from %s (%d iteration(s))\n",
           total_written, filepath, iteration);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_play_file, acmf_play_file_handler, play PCM file <path> [rate] [channels] [count]);
#endif
/* ======== vintf_a2dp [duration_sec] ======== */
static int vintf_a2dp_handler(int argc, char **argv)
{
    int duration = parse_duration_arg(argc, argv, 5, 30);

    printf("Starting direct A2DP test for %ds...\n", duration);
    return direct_bt_run(DIRECT_BT_MODE_A2DP, duration);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vintf_a2dp, vintf_a2dp_handler, direct A2DP source test without ACMF [duration_sec]);

/* ======== acmf_duplex [duration_sec] ======== */
static int acmf_duplex_handler(int argc, char **argv)
{
    int duration = 5;
    acmf_config_t hfp_fmt = {
        .sample_rate = 0,
        .channels = DUPLEX_FMT_CH,
        .bits_per_sample = DUPLEX_FMT_BITS,
    };
    acmf_handle_t *in_handle = NULL;
    acmf_handle_t *out_handle = NULL;
    lisa_device_t *speaker_dev = NULL;
    int written = 0;
    int ret = 0;
    bool speaker_owned = false;
    bool pa_owned = false;

    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 30) {
            printf("Invalid duration, using 5s\n");
            duration = 5;
        }
    }

    if (!bt_manager_is_connected()) {
        printf("Bluetooth is not connected\n");
        return -1;
    }

    if (s_duplex.speaker_task || s_duplex.speaker_queue) {
        printf("Duplex speaker path is busy\n");
        return -1;
    }

    acmf_bt_set_profile(ACMF_BT_PROFILE_HFP);

    in_handle = acmf_handle_open("bluetooth", ACMF_CAP_INPUT, &hfp_fmt);
    if (!in_handle) {
        printf("Failed to open bluetooth input handle\n");
        return -1;
    }

    acmf_hw_config_t bt_hw = {0};
    ret = acmf_handle_get_hw_config(in_handle, &bt_hw);
    if (ret != 0) {
        printf("Failed to query bluetooth HFP format: %d\n", ret);
        ret = -1;
        goto cleanup;
    }

    if ((bt_hw.sample_rate != DUPLEX_HFP_CVSD_RATE &&
         bt_hw.sample_rate != DUPLEX_HFP_MSBC_RATE) ||
        bt_hw.channels != DUPLEX_FMT_CH ||
        bt_hw.bits_per_sample != DUPLEX_FMT_BITS) {
        printf("Unsupported HFP codec for acmf_duplex: hw=%uHz/%uch/%ubit, need CVSD %uHz or mSBC %uHz, %uch/%ubit\n",
               bt_hw.sample_rate, bt_hw.channels, bt_hw.bits_per_sample,
               DUPLEX_HFP_CVSD_RATE, DUPLEX_HFP_MSBC_RATE,
               DUPLEX_FMT_CH, DUPLEX_FMT_BITS);
        ret = -1;
        goto cleanup;
    }
    printf("HFP negotiated %s: hw=%uHz/%uch/%ubit\n",
           bt_hw.sample_rate == DUPLEX_HFP_MSBC_RATE ? "mSBC" : "CVSD",
           bt_hw.sample_rate, bt_hw.channels, bt_hw.bits_per_sample);

    hfp_fmt.sample_rate = bt_hw.sample_rate;
    hfp_fmt.channels = bt_hw.channels;
    hfp_fmt.bits_per_sample = bt_hw.bits_per_sample;

    out_handle = acmf_handle_open("bluetooth", ACMF_CAP_OUTPUT, &hfp_fmt);
    if (!out_handle) {
        printf("Failed to open bluetooth output handle\n");
        ret = -1;
        goto cleanup;
    }

    speaker_dev = lisa_device_get("audio0");
    if (!speaker_dev) {
        printf("Failed to get audio0 device\n");
        ret = -1;
        goto cleanup;
    }

    lisa_audio_play_config_t play_config = {
        .format = {
            .sample_rate = convert_sample_rate(bt_hw.sample_rate),
            .channels = convert_channels(bt_hw.channels),
            .sample_bits = convert_bits(bt_hw.bits_per_sample),
        },
        .gain = {
            .analog_gain = -10,
            .digital_gain = -10,
        },
        .buffer_count = 3,
        .buffer_samples = duplex_speaker_buffer_samples(bt_hw.sample_rate),
    };

    lisa_audio_play_stop(speaker_dev);
    ret = lisa_audio_play_config(speaker_dev, &play_config);
    if (ret != 0) {
        printf("Speaker config failed: %d\n", ret);
        ret = -1;
        goto cleanup;
    }

    ret = lisa_audio_play_start(speaker_dev);
    if (ret != 0) {
        printf("Speaker start failed: %d\n", ret);
        ret = -1;
        goto cleanup;
    }
    speaker_owned = true;

#if CONFIG_APP_PLAYER
    ret = shell_acmf_pa_on();
    if (ret != 0) {
        printf("Speaker PA on failed: %d\n", ret);
        ret = -1;
        goto cleanup;
    }
    pa_owned = true;
#endif

    s_duplex.mic_samples = 0;
    s_duplex.played_samples = 0;
    s_duplex.dropped_samples = 0;
    s_duplex.speaker_write_fail = 0;
    s_duplex.callback_busy = false;
    s_duplex.speaker_stop = false;
    s_duplex.speaker_dev = speaker_dev;
    s_duplex.speaker_buffer_samples = play_config.buffer_samples;
    s_duplex.speaker_queue = xQueueCreate(DUPLEX_SPEAKER_QUEUE_DEPTH,
                                          sizeof(duplex_speaker_msg_t));
    if (s_duplex.speaker_queue == NULL) {
        printf("Speaker queue create failed\n");
        ret = -1;
        goto cleanup;
    }

    if (xTaskCreate(duplex_speaker_task,
                    "duplex_spk",
                    DUPLEX_SPEAKER_TASK_STACK_SIZE,
                    NULL,
                    DUPLEX_SPEAKER_TASK_PRIORITY,
                    &s_duplex.speaker_task) != pdPASS) {
        printf("Speaker task create failed\n");
        ret = -1;
        goto cleanup;
    }

    s_duplex.active = true;

    ret = acmf_handle_capture_register(in_handle, duplex_capture_cb, NULL);
    if (ret != 0) {
        printf("Capture register failed: %d\n", ret);
        ret = -1;
        goto cleanup;
    }

    int chunk_samples = duplex_frame_samples(bt_hw.sample_rate);
    int16_t chunk[512];
    float phase = 0.0f;

    printf("Duplex sample %ds @ %uHz/%uch, write chunk=%d samples...\n",
           duration, bt_hw.sample_rate, bt_hw.channels, chunk_samples);

    int total_samples = (int)bt_hw.sample_rate * duration;

    while (written < total_samples) {
        int n = total_samples - written;
        if (n > chunk_samples) {
            n = chunk_samples;
        }

        direct_bt_fill_tone(chunk, n, bt_hw.sample_rate, bt_hw.channels, &phase);

        ret = acmf_handle_write(out_handle,
                                chunk,
                                n);
        if (ret < 0) {
            printf("Write failed: %d\n", ret);
            ret = -1;
            break;
        }
        written += ret;
    }

    ret = (ret < 0) ? -1 : 0;

cleanup:
    s_duplex.active = false;

    if (in_handle) {
        acmf_handle_capture_unregister(in_handle);
    }
    for (int i = 0; i < 100 && s_duplex.callback_busy; i++) {
        lisa_thread_mdelay(1);
    }

    s_duplex.speaker_stop = true;
    if (s_duplex.speaker_queue) {
        duplex_speaker_msg_t stop_msg = {0};
        xQueueSend(s_duplex.speaker_queue, &stop_msg, 0);
    }
    for (int i = 0; i < 200 && s_duplex.speaker_task; i++) {
        lisa_thread_mdelay(5);
    }
    if (out_handle) {
        acmf_handle_close(out_handle);
        out_handle = NULL;
    }
    if (in_handle) {
        acmf_handle_close(in_handle);
        in_handle = NULL;
    }
    if (s_duplex.speaker_queue && s_duplex.speaker_task == NULL) {
        vQueueDelete(s_duplex.speaker_queue);
        s_duplex.speaker_queue = NULL;
    }
    s_duplex.speaker_dev = NULL;
    if (speaker_owned) {
        lisa_audio_play_stop(speaker_dev);
    }
#if CONFIG_APP_PLAYER
    shell_acmf_pa_off_if_owned(&pa_owned);
#endif

    printf("Duplex done: wrote %d samples, captured %d samples, played %d samples, dropped %d, speaker_err %d\n",
           written, s_duplex.mic_samples, s_duplex.played_samples,
           s_duplex.dropped_samples, s_duplex.speaker_write_fail);
    return ret;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_duplex, acmf_duplex_handler, open input+output and continuously write tone [duration_sec]);

/* ======== vintf_hfp [duration_sec] ======== */
static int vintf_hfp_handler(int argc, char **argv)
{
    int duration = parse_duration_arg(argc, argv, 5, 30);

    printf("Starting direct HFP test for %ds...\n", duration);
    return direct_bt_run(DIRECT_BT_MODE_HFP, duration);
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 vintf_hfp, vintf_hfp_handler, direct HFP full-duplex test without ACMF [duration_sec]);

/* ======== acmf_loopback [duration_sec] ======== */
static int acmf_loopback_handler(int argc, char **argv)
{
    int duration = 5;
    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 10) {
            printf("Invalid duration (max 10s), using 5s\n");
            duration = 5;
        }
    }

    int total_samples = SHELL_FMT_RATE * duration;

    /* Allocate recording buffer */
    s_rec.buf = lisa_mem_alloc(total_samples * sizeof(int16_t));
    if (!s_rec.buf) {
        printf("Failed to alloc %d bytes\n",
               (int)(total_samples * sizeof(int16_t)));
        return -1;
    }

    /* Phase 1: Record */
    acmf_handle_t *in_handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_INPUT, &s_shell_fmt);
    if (!in_handle) {
        printf("Failed to open input handle\n");
        lisa_mem_free(s_rec.buf);
        s_rec.buf = NULL;
        return -1;
    }

    s_rec.buf_capacity = total_samples;
    s_rec.buf_count = 0;
    s_rec.active = true;

    int ret = acmf_handle_capture_register(in_handle, rec_capture_cb, NULL);
    if (ret != 0) {
        printf("Capture register failed: %d\n", ret);
        acmf_handle_close(in_handle);
        lisa_mem_free(s_rec.buf);
        s_rec.buf = NULL;
        return -1;
    }

    printf("Recording %ds @ %uHz...\n", duration, SHELL_FMT_RATE);

    for (int i = 0; i < duration * 100 && s_rec.active; i++) {
        lisa_thread_mdelay(10);
    }

    acmf_handle_capture_unregister(in_handle);
    acmf_handle_close(in_handle);
    s_rec.active = false;

    int recorded = s_rec.buf_count;
    printf("Recorded %d samples, playing back...\n", recorded);

    /* Phase 2: Play back */
    if (recorded <= 0) {
        printf("Nothing recorded\n");
        lisa_mem_free(s_rec.buf);
        s_rec.buf = NULL;
        return -1;
    }

    acmf_handle_t *out_handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &s_shell_fmt);
    if (!out_handle) {
        printf("Failed to open output handle\n");
        lisa_mem_free(s_rec.buf);
        s_rec.buf = NULL;
        return -1;
    }

    bool pa_owned = false;
#if CONFIG_APP_PLAYER
    ret = shell_acmf_pa_on_for_output(out_handle, &pa_owned);
    if (ret != 0) {
        printf("Speaker PA on failed: %d\n", ret);
        acmf_handle_close(out_handle);
        lisa_mem_free(s_rec.buf);
        s_rec.buf = NULL;
        return -1;
    }
#endif

    int written = 0;
    while (written < recorded) {
        int n = recorded - written;
        if (n > 512) {
            n = 512;
        }
        ret = acmf_handle_write(out_handle, &s_rec.buf[written], n);
        if (ret < 0) {
            printf("Write failed: %d\n", ret);
            break;
        }
        written += n;
    }

    acmf_handle_close(out_handle);
#if CONFIG_APP_PLAYER
    shell_acmf_pa_off_if_owned(&pa_owned);
#endif
    lisa_mem_free(s_rec.buf);
    s_rec.buf = NULL;

    printf("Playback done (%d samples)\n", written);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_loopback, acmf_loopback_handler, record then playback [duration_sec]);

/* ======== acmf_bt_profile [a2dp|hfp] ======== */
static int acmf_bt_profile_handler(int argc, char **argv)
{
    if (argc < 2) {
        int profile = acmf_bt_get_profile();
        uint32_t caps = acmf_bt_get_profile_caps();
        printf("BT profile: %s\n",
               profile == ACMF_BT_PROFILE_HFP ? "hfp" : "a2dp");
        printf("BT caps: a2dp=%d hfp=%d\n",
               !!(caps & ACMF_BT_PROFILE_CAP_A2DP),
               !!(caps & ACMF_BT_PROFILE_CAP_HFP));
        return 0;
    }

    int profile;
    if (strcmp(argv[1], "hfp") == 0) {
        profile = ACMF_BT_PROFILE_HFP;
    } else if (strcmp(argv[1], "a2dp") == 0) {
        profile = ACMF_BT_PROFILE_A2DP;
    } else {
        printf("Usage: acmf_bt_profile [a2dp|hfp]\n");
        return -1;
    }

    int ret = acmf_bt_set_profile(profile);
    if (ret != 0) {
        printf("Set profile failed: %d\n", ret);
        return ret;
    }
    printf("BT profile set to %s\n", argv[1]);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_bt_profile, acmf_bt_profile_handler, get or set BT profile [a2dp|hfp]);

/* ======== acmf_cards ======== */
static int acmf_cards_handler(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    acmf_card_t *cards[8];
    int count = acmf_card_list(cards, 8);
    if (count <= 0) {
        printf("No cards registered\n");
        return 0;
    }

    printf("=== ACMF Cards (%d) ===\n", count);
    for (int i = 0; i < count; i++) {
        const char *name = acmf_card_get_name(cards[i]);
        acmf_cap_t caps = acmf_card_get_caps(cards[i]);
        printf("  [%d] %-12s caps=0x%x(%s%s)\n", i, name, caps,
               (caps & ACMF_CAP_INPUT) ? "IN" : "",
               (caps & ACMF_CAP_OUTPUT) ? "OUT" : "");
    }
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_cards, acmf_cards_handler, list registered audio cards);
