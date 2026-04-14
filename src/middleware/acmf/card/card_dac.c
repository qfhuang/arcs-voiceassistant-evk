/**
 * Copyright (c) 2026, LISTENAI
 *
 * ACMF card adapter — Internal DAC (output only).
 * Wraps lisa_audio play APIs. No resampling — handled by ACMF handle layer.
 */

#include "acmf.h"

#include <string.h>
#include <errno.h>

#include <lisa_device.h>
#include <lisa_audio.h>

#define TAG "acmf_dac"
#include <lisa_log.h>

#define DAC_HW_RATE     16000
#define DAC_HW_CHANNELS 1
#define DAC_HW_BITS     16

struct dac_ctx {
    lisa_device_t *dev;
};

static struct dac_ctx s_dac_ctx;

static int dac_open(void *ctx)
{
    struct dac_ctx *c = ctx;

    c->dev = lisa_device_get("audio0");
    if (!c->dev) {
        LISA_LOGE(TAG, "failed to get audio0 device");
        return -ENODEV;
    }

    LISA_LOGI(TAG, "opened");
    return 0;
}

static void dac_close(void *ctx)
{
    struct dac_ctx *c = ctx;
    c->dev = NULL;
    LISA_LOGI(TAG, "closed");
}

static int dac_write(void *ctx, const int16_t *data, int samples)
{
    struct dac_ctx *c = ctx;
    if (!c->dev) return -EINVAL;
    return lisa_audio_play_write(c->dev, data, (uint32_t)samples);
}

static int dac_get_hw_config(void *ctx, acmf_hw_config_t *cfg)
{
    (void)ctx;
    cfg->sample_rate = DAC_HW_RATE;
    cfg->channels = DAC_HW_CHANNELS;
    cfg->bits_per_sample = DAC_HW_BITS;
    return 0;
}

static const acmf_ops_t s_dac_ops = {
    .open = dac_open,
    .close = dac_close,
    .write = dac_write,
    .get_hw_config = dac_get_hw_config,
};

acmf_card_t *acmf_card_dac_init(void)
{
    memset(&s_dac_ctx, 0, sizeof(s_dac_ctx));
    return acmf_card_register("dac", ACMF_CAP_OUTPUT, 0, 10, &s_dac_ops, &s_dac_ctx);
}
