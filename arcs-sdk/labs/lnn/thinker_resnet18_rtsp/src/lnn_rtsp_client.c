#define LOG_TAG "lnn_rtsp_cp"

#include <lisa_log.h>
#include <stdint.h>
#include <stdio.h>

#include "lnn_rtsp_client.h"

static uint32_t frame_count;
static uint32_t last_result_seq = UINT32_MAX;
static uint32_t last_result_state = UINT32_MAX;

static uint8_t clamp_u8(int32_t value)
{
    if (value < 0) {
        return 0;
    }
    if (value > 255) {
        return 255;
    }
    return (uint8_t)value;
}

static void yuyv_pixel_to_rgb(const uint8_t *pair, bool second,
                              uint8_t *red, uint8_t *green, uint8_t *blue)
{
    int32_t y = pair[second ? 2 : 0];
    int32_t u = pair[1];
    int32_t v = pair[3];
    int32_t c = y - 16;
    int32_t d = u - 128;
    int32_t e = v - 128;

    if (c < 0) {
        c = 0;
    }
    *red = clamp_u8((298 * c + 409 * e + 128) >> 8);
    *green = clamp_u8((298 * c - 100 * d - 208 * e + 128) >> 8);
    *blue = clamp_u8((298 * c + 516 * d + 128) >> 8);
}

static int8_t quantize_input(uint8_t value, uint32_t channel)
{
    static const double mean[] = {0.5070751592371323, 0.48654887331495095, 0.4409178433670343};
    static const double std[] = {0.2673342858792401, 0.2564384629170883, 0.27615047132568404};
    double normalized = ((double)value / 255.0 - mean[channel]) / std[channel];
    double scaled = normalized * 64.0;
    int32_t quantized = (int32_t)(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);

    if (quantized > 127) {
        quantized = 127;
    } else if (quantized < -128) {
        quantized = -128;
    }
    return (int8_t)quantized;
}

static void preprocess_yuyv(const uint8_t *pixels, uint32_t width, uint32_t height, int8_t *output)
{
    uint32_t crop = width < height ? width : height;
    uint32_t x0 = (width - crop) / 2U;
    uint32_t y0 = (height - crop) / 2U;
    const uint32_t plane_size = LNN_RESNET18_REAL_INPUT_WIDTH * LNN_RESNET18_REAL_INPUT_HEIGHT;

    for (uint32_t y = 0; y < LNN_RESNET18_REAL_INPUT_HEIGHT; y++) {
        for (uint32_t x = 0; x < LNN_RESNET18_REAL_INPUT_WIDTH; x++) {
            uint32_t src_x = x0 + x * crop / LNN_RESNET18_REAL_INPUT_WIDTH;
            uint32_t src_y = y0 + y * crop / LNN_RESNET18_REAL_INPUT_HEIGHT;
            uint32_t pair_x = src_x & ~1U;
            const uint8_t *pair = pixels + (src_y * width + pair_x) * 2U;
            uint8_t red, green, blue;
            uint32_t offset = y * LNN_RESNET18_REAL_INPUT_WIDTH + x;

            yuyv_pixel_to_rgb(pair, (src_x & 1U) != 0U, &red, &green, &blue);
            output[offset] = quantize_input(red, 0);
            output[plane_size + offset] = quantize_input(green, 1);
            output[2U * plane_size + offset] = quantize_input(blue, 2);
        }
    }
}

static void log_result_if_changed(volatile lnn_resnet18_real_ipc_t *ipc)
{
    if (ipc->seq == last_result_seq && ipc->state == last_result_state) {
        return;
    }

    last_result_seq = ipc->seq;
    last_result_state = ipc->state;
    if (ipc->state == LNN_RESNET18_REAL_STATE_DONE) {
        LOGI("inference result: seq=%u label=%s score=%d index=%d",
             ipc->seq, (const char *)ipc->result_label,
             ipc->result_score, ipc->result_index);
    } else if (ipc->state == LNN_RESNET18_REAL_STATE_ERROR) {
        LOGE("inference failed: seq=%u message=%s", ipc->seq, (const char *)ipc->message);
    }
}

void lnn_rtsp_process_yuyv_frame(const uint8_t *pixels, uint32_t width, uint32_t height)
{
    volatile lnn_resnet18_real_ipc_t *ipc = lnn_resnet18_real_ipc_get();

    if (pixels == NULL || width < 2U || height == 0U) {
        return;
    }

    lnn_ipc_lock();
    lnn_ipc_cache_invalidate(ipc);
    log_result_if_changed(ipc);

    frame_count++;
    if ((frame_count % CONFIG_LNN_RTSP_INFERENCE_INTERVAL) != 0U ||
        !lnn_ipc_ready_for_request(ipc)) {
        lnn_ipc_unlock();
        return;
    }

    preprocess_yuyv(pixels, width, height, (int8_t *)ipc->input);
    ipc->seq++;
    ipc->state = LNN_RESNET18_REAL_STATE_REQUEST;
    ipc->input_width = LNN_RESNET18_REAL_INPUT_WIDTH;
    ipc->input_height = LNN_RESNET18_REAL_INPUT_HEIGHT;
    ipc->input_bytes = LNN_RESNET18_REAL_INPUT_BYTES;
    ipc->result_label[0] = '\0';
    ipc->label_len = 0;
    ipc->result_score = 0;
    ipc->result_index = -1;
    (void)snprintf((char *)ipc->message, LNN_RESNET18_REAL_MESSAGE_MAX,
                   "CP RTSP request seq=%u", ipc->seq);

    uint32_t seq = ipc->seq;
    lnn_ipc_cache_flush(ipc);
    lnn_ipc_unlock();

    if (lnn_ipc_notify_ap(seq) != 0) {
        LOGW("failed to notify AP for seq=%u", seq);
    }
}
