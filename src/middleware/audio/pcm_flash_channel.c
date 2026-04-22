#define TAG "pcm_flash_channel"

#include "pcm_flash_channel.h"
#include <stdbool.h>
#include <string.h>
#include "lisa_device.h"
#include "lisa_log.h"
#include "lisa_mem.h"
#include "lisa_thread.h"

typedef struct {
    pcm_input_channel_t base;
    pcm_flash_channel_config_t config;
    pcm_input_format_t format;
    uint32_t cursor;
    volatile bool paused;
    volatile bool started;
} pcm_flash_channel_t;

static uint32_t _pcm_flash_channel_bytes_per_sample(const pcm_flash_channel_config_t *config)
{
    if (config == NULL || config->bits_per_sample == 0) {
        return 0;
    }

    return (uint32_t)config->channels * ((uint32_t)config->bits_per_sample / 8U);
}

static int _pcm_flash_channel_validate_config(const pcm_flash_channel_config_t *config)
{
    uint32_t bytes_per_sample;

    if (config == NULL || config->flash_addr == 0U || config->data_size == 0U ||
        config->sample_rate == 0U || config->frame_bytes == 0U) {
        return LISA_DEVICE_ERR_INVALID;
    }

    if (config->channels != 1U && config->channels != 2U) {
        return LISA_DEVICE_ERR_INVALID;
    }

    if (config->bits_per_sample != 16U) {
        return LISA_DEVICE_ERR_INVALID;
    }

    bytes_per_sample = _pcm_flash_channel_bytes_per_sample(config);
    if (bytes_per_sample == 0U || (config->frame_bytes % bytes_per_sample) != 0U) {
        return LISA_DEVICE_ERR_INVALID;
    }

    return LISA_DEVICE_OK;
}

static int _pcm_flash_channel_open(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;
    int ret;

    if (handle == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    ret = _pcm_flash_channel_validate_config(&handle->config);
    if (ret != LISA_DEVICE_OK) {
        LISA_LOGE(TAG, "invalid config: addr=0x%08x size=%u rate=%u frame=%u ch=%u bits=%u",
                  handle->config.flash_addr,
                  handle->config.data_size,
                  handle->config.sample_rate,
                  handle->config.frame_bytes,
                  handle->config.channels,
                  handle->config.bits_per_sample);
        return ret;
    }

    channel->state = PCM_INPUT_CHANNEL_STATE_OPEN;
    return LISA_DEVICE_OK;
}

static int _pcm_flash_channel_start(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;
    int ret;

    if (handle == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    ret = _pcm_flash_channel_open(channel);
    if (ret != LISA_DEVICE_OK) {
        return ret;
    }

    handle->cursor = 0;
    handle->paused = false;
    handle->started = true;
    channel->state = PCM_INPUT_CHANNEL_STATE_STARTED;
    return LISA_DEVICE_OK;
}

static int _pcm_flash_channel_read_frame(pcm_input_channel_t *channel,
                                         pcm_input_frame_t *frame,
                                         uint32_t timeout_ms)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;
    uint32_t remaining;
    uint32_t chunk;
    uint32_t wait_ms;

    if (handle == NULL || frame == NULL || handle->started == false) {
        return LISA_DEVICE_ERR_INVALID;
    }

    if (handle->paused) {
        wait_ms = (timeout_ms == 0U || timeout_ms > 10U) ? 10U : timeout_ms;
        lisa_thread_delay(wait_ms);
        return LISA_DEVICE_ERR_TIMEOUT;
    }

    if (handle->cursor >= handle->config.data_size) {
        if (handle->config.loop) {
            handle->cursor = 0;
        } else {
            handle->started = false;
            channel->state = PCM_INPUT_CHANNEL_STATE_STOPPED;
            return LISA_DEVICE_ERR_NOT_READY;
        }
    }

    remaining = handle->config.data_size - handle->cursor;
    chunk = (remaining > handle->config.frame_bytes) ? handle->config.frame_bytes : remaining;
    if (chunk == 0U) {
        return LISA_DEVICE_ERR_TIMEOUT;
    }

    frame->data = (const uint8_t *)(uintptr_t)(handle->config.flash_addr + handle->cursor);
    frame->size = chunk;
    handle->cursor += chunk;
    return LISA_DEVICE_OK;
}

static int _pcm_flash_channel_pause(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;

    if (handle == NULL || handle->started == false) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->paused = true;
    return LISA_DEVICE_OK;
}

static int _pcm_flash_channel_resume(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;

    if (handle == NULL || handle->started == false) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->paused = false;
    return LISA_DEVICE_OK;
}

static int _pcm_flash_channel_stop(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;

    if (handle == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    handle->started = false;
    handle->paused = false;
    channel->state = PCM_INPUT_CHANNEL_STATE_STOPPED;
    return LISA_DEVICE_OK;
}

static void _pcm_flash_channel_close(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;

    if (handle == NULL) {
        return;
    }

    handle->started = false;
    handle->paused = false;
    handle->cursor = 0;
    channel->state = PCM_INPUT_CHANNEL_STATE_CLOSED;
}

static int _pcm_flash_channel_get_format(pcm_input_channel_t *channel, pcm_input_format_t *format)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;

    if (handle == NULL || format == NULL) {
        return LISA_DEVICE_ERR_INVALID;
    }

    memcpy(format, &handle->format, sizeof(*format));
    return LISA_DEVICE_OK;
}

static void _pcm_flash_channel_do_destroy(pcm_input_channel_t *channel)
{
    pcm_flash_channel_t *handle = (pcm_flash_channel_t *)channel;

    if (handle == NULL) {
        return;
    }

    _pcm_flash_channel_close(channel);
    lisa_mem_free(handle);
}

static const pcm_input_channel_ops_t s_pcm_flash_channel_ops = {
    .open = _pcm_flash_channel_open,
    .start = _pcm_flash_channel_start,
    .read_frame = _pcm_flash_channel_read_frame,
    .pause = _pcm_flash_channel_pause,
    .resume = _pcm_flash_channel_resume,
    .stop = _pcm_flash_channel_stop,
    .close = _pcm_flash_channel_close,
    .get_format = _pcm_flash_channel_get_format,
    .destroy = _pcm_flash_channel_do_destroy,
};

void pcm_flash_channel_fill_default_config(pcm_flash_channel_config_t *config)
{
    if (config == NULL) {
        return;
    }

    memset(config, 0, sizeof(*config));
    config->flash_addr = CONFIG_PCM_FLASH_TEST_ADDR;
    config->data_size = CONFIG_PCM_FLASH_TEST_SIZE;
    config->sample_rate = CONFIG_PCM_FLASH_TEST_SAMPLE_RATE;
    config->frame_bytes = CONFIG_PCM_FLASH_TEST_FRAME_BYTES;
    config->channels = (uint8_t)CONFIG_PCM_FLASH_TEST_CHANNELS;
    config->bits_per_sample = (uint8_t)CONFIG_PCM_FLASH_TEST_BITS_PER_SAMPLE;
#ifdef CONFIG_PCM_FLASH_TEST_LOOP
    config->loop = true;
#else
    config->loop = false;
#endif
}

pcm_input_channel_t *pcm_flash_channel_create(const pcm_flash_channel_config_t *config)
{
    pcm_flash_channel_t *handle;

    if (_pcm_flash_channel_validate_config(config) != LISA_DEVICE_OK) {
        return NULL;
    }

    handle = (pcm_flash_channel_t *)lisa_mem_calloc(1, sizeof(*handle));
    if (handle == NULL) {
        return NULL;
    }

    handle->base.name = "pcm_flash_channel";
    handle->base.ops = &s_pcm_flash_channel_ops;
    handle->base.state = PCM_INPUT_CHANNEL_STATE_CLOSED;
    memcpy(&handle->config, config, sizeof(handle->config));
    handle->format.sample_rate = config->sample_rate;
    handle->format.channels = config->channels;
    handle->format.bits_per_sample = config->bits_per_sample;

    return &handle->base;
}

void pcm_flash_channel_destroy(pcm_input_channel_t *channel)
{
    pcm_input_channel_destroy(channel);
}
