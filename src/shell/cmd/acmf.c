#include "stdint.h"
#include "stdio.h"
#include "stdlib.h"
#include "string.h"

#include "shell.h"
#include "acmf.h"
#include "acmf_bt.h"
#include "lisa_device.h"
#include "lisa_audio.h"
#include "lisa_mem.h"
#include "lisa_thread.h"

#ifdef CONFIG_FILE_SYSTEM
#include <fcntl.h>
#include <unistd.h>
#endif

#include "../../../arcs-sdk/samples/bluetooth/classic/hfp_source/src/audio_pcm.h"
#include "../../../arcs-sdk/samples/bluetooth/classic/hfp_source/src/audio_pcm_8k.h"

#define TAG "shell-acmf"
#include "lisa_log.h"

/* Default format for shell commands */
#define SHELL_FMT_RATE 16000
#define SHELL_FMT_CH   1
#define SHELL_FMT_BITS 16
#define HFP_FRAME_SAMPLES ((SHELL_FMT_RATE * 15) / 2000)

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
    volatile int speaker_write_fail;
    volatile bool active;
    volatile bool callback_busy;
    lisa_device_t *speaker_dev;
} s_duplex;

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


static void duplex_capture_cb(const acmf_capture_event_t *event, void *user_data)
{
    (void)user_data;
    if (!s_duplex.active || !event->mic_data || event->mic_samples <= 0) {
        return;
    }

    s_duplex.callback_busy = true;
    s_duplex.mic_samples += event->mic_samples;

    if (s_duplex.speaker_dev) {
        int ret = lisa_audio_play_write(s_duplex.speaker_dev,
                                        event->mic_data,
                                        (uint32_t)event->mic_samples);
        if (ret > 0) {
            s_duplex.played_samples += ret;
        } else if (ret < 0 && s_duplex.speaker_write_fail == 0) {
            s_duplex.speaker_write_fail = ret;
            printf("Speaker write failed: %d\n", ret);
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
    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 30) {
            printf("Invalid duration, using 5s\n");
            duration = 5;
        }
    }

    acmf_handle_t *handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &s_shell_fmt);
    if (!handle) {
        printf("Failed to open output handle\n");
        return -1;
    }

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
        int ret = acmf_handle_write(handle, chunk, n);
        if (ret < 0) {
            printf("Write failed: %d\n", ret);
            break;
        }
        written += n;
    }

    acmf_handle_close(handle);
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
    close(fd);
    printf("Played %d samples from %s (%d iteration(s))\n",
           total_written, filepath, iteration);
    return 0;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_play_file, acmf_play_file_handler, play PCM file <path> [rate] [channels] [count]);
#endif

/* ======== acmf_duplex [duration_sec] ======== */
static int acmf_duplex_handler(int argc, char **argv)
{
    int duration = 5;
    acmf_handle_t *in_handle = NULL;
    acmf_handle_t *out_handle = NULL;
    lisa_device_t *speaker_dev = NULL;
    int written = 0;
    int ret = 0;
    bool speaker_owned = false;

    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 30) {
            printf("Invalid duration, using 5s\n");
            duration = 5;
        }
    }

    in_handle = acmf_handle_open("bluetooth", ACMF_CAP_INPUT, &s_shell_fmt);
    if (!in_handle) {
        printf("Failed to open bluetooth input handle\n");
        return -1;
    }

    out_handle = acmf_handle_open("bluetooth", ACMF_CAP_OUTPUT, &s_shell_fmt);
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
            .sample_rate = convert_sample_rate(SHELL_FMT_RATE),
            .channels = convert_channels(SHELL_FMT_CH),
            .sample_bits = convert_bits(SHELL_FMT_BITS),
        },
        .gain = {
            .analog_gain = -10,
            .digital_gain = -10,
        },
        .buffer_count = 3,
        .buffer_samples = (uint16_t)(SHELL_FMT_RATE * 16 / 1000),
    };

    ret = lisa_audio_play_config(speaker_dev, &play_config);
    if (ret != 0) {
        printf("Speaker config warning: %d, reusing current speaker state\n", ret);
    } else {
        speaker_owned = true;
    }

    ret = lisa_audio_play_start(speaker_dev);
    if (ret != 0) {
        printf("Speaker start failed: %d\n", ret);
        ret = -1;
        goto cleanup;
    }
    s_duplex.mic_samples = 0;
    s_duplex.played_samples = 0;
    s_duplex.speaker_write_fail = 0;
    s_duplex.callback_busy = false;
    s_duplex.speaker_dev = speaker_dev;
    s_duplex.active = true;

    ret = acmf_handle_capture_register(in_handle, duplex_capture_cb, NULL);
    if (ret != 0) {
        printf("Capture register failed: %d\n", ret);
        ret = -1;
        goto cleanup;
    }

    int chunk_samples = HFP_FRAME_SAMPLES;
    if (chunk_samples <= 0 || chunk_samples > 512) {
        chunk_samples = 120;
    }

    const uint8_t *audio_data = audio_pcm;
    uint32_t audio_data_len = audio_pcm_len;
    if (SHELL_FMT_RATE == 8000) {
        audio_data = audio_pcm_8k;
        audio_data_len = audio_pcm_8k_len;
    }

    uint32_t offset = 0;

    printf("Duplex sample %ds @ %uHz/%uch, write chunk=%d samples...\n",
           duration, SHELL_FMT_RATE, SHELL_FMT_CH, chunk_samples);

    int total_samples = SHELL_FMT_RATE * duration;

    while (written < total_samples) {
        int n = total_samples - written;
        if (n > chunk_samples) {
            n = chunk_samples;
        }

        uint32_t n_bytes = (uint32_t)(n * sizeof(int16_t));
        if (offset + n_bytes > audio_data_len) {
            offset = 0;
        }

        ret = acmf_handle_write(out_handle,
                                (const int16_t *)&audio_data[offset],
                                n);
        if (ret < 0) {
            printf("Write failed: %d\n", ret);
            ret = -1;
            break;
        }
        offset += (uint32_t)(ret * sizeof(int16_t));
        if (offset >= audio_data_len) {
            offset = 0;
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
    s_duplex.speaker_dev = NULL;
    if (speaker_owned) {
        lisa_audio_play_stop(speaker_dev);
    }
    if (out_handle) {
        acmf_handle_close(out_handle);
    }
    if (in_handle) {
        acmf_handle_close(in_handle);
    }

    printf("Duplex done: wrote %d samples, captured %d samples, played %d samples\n",
           written, s_duplex.mic_samples, s_duplex.played_samples);
    return ret;
}

SHELL_EXPORT_CMD(SHELL_CMD_PERMISSION(0) | SHELL_CMD_TYPE(SHELL_TYPE_CMD_MAIN) | SHELL_CMD_DISABLE_RETURN,
                 acmf_duplex, acmf_duplex_handler, open input+output and continuously write tone [duration_sec]);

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
