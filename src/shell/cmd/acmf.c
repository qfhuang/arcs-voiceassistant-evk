#include "stdint.h"
#include "stdio.h"
#include "stdlib.h"
#include "string.h"

#include "shell.h"
#include "acmf.h"
#include "lisa_mem.h"
#include "lisa_thread.h"

#define TAG "shell-acmf"
#include "lisa_log.h"

/* Default format for shell commands */
#define SHELL_FMT_RATE 16000
#define SHELL_FMT_CH   1
#define SHELL_FMT_BITS 16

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
    volatile bool active;
} s_duplex;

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

    s_duplex.mic_samples += event->mic_samples;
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

/* ======== acmf_duplex [duration_sec] ======== */
static int acmf_duplex_handler(int argc, char **argv)
{
    int duration = 5;
    if (argc >= 2) {
        duration = atoi(argv[1]);
        if (duration <= 0 || duration > 30) {
            printf("Invalid duration, using 5s\n");
            duration = 5;
        }
    }

    acmf_handle_t *in_handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_INPUT, &s_shell_fmt);
    if (!in_handle) {
        printf("Failed to open input handle\n");
        return -1;
    }

    acmf_handle_t *out_handle = acmf_handle_open(ACMF_DEFAULT, ACMF_CAP_OUTPUT, &s_shell_fmt);
    if (!out_handle) {
        printf("Failed to open output handle\n");
        acmf_handle_close(in_handle);
        return -1;
    }

    s_duplex.mic_samples = 0;
    s_duplex.active = true;

    int ret = acmf_handle_capture_register(in_handle, duplex_capture_cb, NULL);
    if (ret != 0) {
        printf("Capture register failed: %d\n", ret);
        acmf_handle_close(out_handle);
        acmf_handle_close(in_handle);
        s_duplex.active = false;
        return -1;
    }

    int chunk_samples = SHELL_FMT_RATE / 100;
    if (chunk_samples <= 0 || chunk_samples > 512) {
        chunk_samples = 160;
    }

    printf("Duplex tone %ds @ %uHz/%uch, write chunk=%d samples...\n",
           duration, SHELL_FMT_RATE, SHELL_FMT_CH, chunk_samples);

    int16_t chunk[512];
    int lut_len = sizeof(s_sine_1khz) / sizeof(s_sine_1khz[0]);
    int phase = 0;
    int total_samples = SHELL_FMT_RATE * duration;
    int written = 0;

    while (written < total_samples) {
        int n = total_samples - written;
        if (n > chunk_samples) {
            n = chunk_samples;
        }

        for (int i = 0; i < n; i++) {
            chunk[i] = s_sine_1khz[phase % lut_len];
            phase++;
        }

        ret = acmf_handle_write(out_handle, chunk, n);
        if (ret < 0) {
            printf("Write failed: %d\n", ret);
            break;
        }
        written += ret;

        /* Pace writes close to realtime so BT open/close timing matches field use. */
        lisa_thread_mdelay(10);
    }

    s_duplex.active = false;
    acmf_handle_capture_unregister(in_handle);
    acmf_handle_close(out_handle);
    acmf_handle_close(in_handle);

    printf("Duplex done: wrote %d samples, captured %d samples\n",
           written, s_duplex.mic_samples);
    return 0;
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
