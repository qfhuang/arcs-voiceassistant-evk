/**
 * Copyright (c) 2026, LISTENAI
 *
 * ACMF card adapter — Internal DAC (output only).
 * Wraps lisa_audio play APIs by default. When CONFIG_ACMF_CARD_DAC_USE_TUNNER
 * is enabled, routes playback through the tunner audio engine instead.
 * Sample rate may be reconfigured at runtime via set_hw_config.
 */

#include "acmf.h"

#include <string.h>
#include <errno.h>
#include <stdbool.h>

#ifdef CONFIG_ACMF_CARD_DAC_USE_TUNNER
#include "tunner_audio_play.h"
#else
#include <lisa_device.h>
#include <lisa_audio.h>
#endif

#define TAG "acmf_dac"
#include <lisa_log.h>

#define DAC_HW_RATE_DEFAULT 16000
#define DAC_HW_CHANNELS     1
#define DAC_HW_BITS         16

struct dac_ctx {
    uint32_t rate;
#ifdef CONFIG_ACMF_CARD_DAC_USE_TUNNER
    bool prepared;
#else
    lisa_device_t *dev;
#endif
};

static struct dac_ctx s_dac_ctx;

static int dac_open(void *ctx)
{
    struct dac_ctx *c = ctx;

    if (c->rate == 0) {
        c->rate = DAC_HW_RATE_DEFAULT;
    }

#ifdef CONFIG_ACMF_CARD_DAC_USE_TUNNER
    int ret = tunner_audio_play_init();
    if (ret) {
        LISA_LOGE(TAG, "tunner_audio_play_init failed: %d", ret);
        return ret;
    }
    ret = tunner_audio_direct_prepare(c->rate);
    if (ret) {
        LISA_LOGE(TAG, "tunner_audio_direct_prepare failed: %d", ret);
        tunner_audio_play_deinit();
        return ret;
    }
    c->prepared = true;
    LISA_LOGI(TAG, "opened (tunner direct) %uHz", c->rate);
#else
    c->dev = lisa_device_get("audio0");
    if (!c->dev) {
        LISA_LOGE(TAG, "failed to get audio0 device");
        return -ENODEV;
    }
    LISA_LOGI(TAG, "opened (lisa_audio) %uHz", c->rate);
#endif
    return 0;
}

static void dac_close(void *ctx)
{
    struct dac_ctx *c = ctx;

#ifdef CONFIG_ACMF_CARD_DAC_USE_TUNNER
    if (c->prepared) {
        (void)tunner_audio_play_drain(1000);
        (void)tunner_audio_play_stop();
        tunner_audio_play_deinit();
        c->prepared = false;
    }
#else
    c->dev = NULL;
#endif
    LISA_LOGI(TAG, "closed");
}

static int dac_write(void *ctx, const int16_t *data, int samples)
{
    struct dac_ctx *c = ctx;

#ifdef CONFIG_ACMF_CARD_DAC_USE_TUNNER
    if (!c->prepared) return -EINVAL;
    return tunner_audio_direct_write(data, (uint32_t)samples * sizeof(int16_t),
                                     c->rate);
#else
    if (!c->dev) return -EINVAL;
    return lisa_audio_play_write(c->dev, data, (uint32_t)samples);
#endif
}

static int dac_get_hw_config(void *ctx, acmf_hw_config_t *cfg)
{
    struct dac_ctx *c = ctx;
    cfg->sample_rate = c->rate ? c->rate : DAC_HW_RATE_DEFAULT;
    cfg->channels = DAC_HW_CHANNELS;
    cfg->bits_per_sample = DAC_HW_BITS;
    return 0;
}

static int dac_set_hw_config(void *ctx, const acmf_hw_config_t *cfg)
{
    struct dac_ctx *c = ctx;

    if (cfg->channels != DAC_HW_CHANNELS || cfg->bits_per_sample != DAC_HW_BITS) {
        LISA_LOGW(TAG, "set_hw_config: unsupported ch=%u bits=%u",
                  cfg->channels, cfg->bits_per_sample);
        return -EINVAL;
    }

    if (cfg->sample_rate == 0 || c->rate == cfg->sample_rate) {
        return 0;
    }

#ifdef CONFIG_ACMF_CARD_DAC_USE_TUNNER
    if (c->prepared) {
        (void)tunner_audio_play_drain(200);
        (void)tunner_audio_play_stop();
        int ret = tunner_audio_direct_prepare(cfg->sample_rate);
        if (ret) {
            LISA_LOGE(TAG, "reprepare %uHz failed: %d", cfg->sample_rate, ret);
            return ret;
        }
    }
    c->rate = cfg->sample_rate;
    LISA_LOGI(TAG, "hw rate set to %uHz", c->rate);
    return 0;
#else
    /* lisa_audio backend: rate is fixed at device level. */
    (void)cfg;
    return -ENOTSUP;
#endif
}

static const acmf_ops_t s_dac_ops = {
    .open = dac_open,
    .close = dac_close,
    .write = dac_write,
    .get_hw_config = dac_get_hw_config,
    .set_hw_config = dac_set_hw_config,
};

acmf_card_t *acmf_card_dac_init(void)
{
    memset(&s_dac_ctx, 0, sizeof(s_dac_ctx));
    s_dac_ctx.rate = DAC_HW_RATE_DEFAULT;
    return acmf_card_register("dac", ACMF_CAP_OUTPUT, 0, 10, &s_dac_ops, &s_dac_ctx);
}
